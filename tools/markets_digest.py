"""Build markets.json, the X3 Markets brief: an edition label, a headline, four
bullets and five number tiles (U.S. 10-year yield, 10Y-2Y spread, USD/ILS,
Brent and gold) with sparklines.

Every hour Python fetches and formats every number from keyless official
sources (U.S. Treasury, Bank of Israel, FRED, NY Fed, gold-api.com). A few
times a day, in the brief windows of slot() (Israel time), GitHub Copilot CLI
writes the headline and bullets from those facts; the text is kept until the
next brief while the tiles keep updating. Copilot never supplies numbers:
validate() rejects any number not found in the facts, advice words and text
the device can't draw, and auto_brief() then writes plain text from templates
(marked AUTO on the device). Device parsing is fixed-size (src/markets.h).

markets-state.json keeps each series (so a failed source keeps its last
values), gold's daily history and the current brief with the values it was
written from ("since last brief").

Usage: python tools/markets_digest.py --output site/markets.json
       [--state site/markets-state.json] [--ai] [--due]
--ai calls `copilot` (Copilot CLI) when a brief is due; --due only prints
whether one is. Standard library only. A failed build leaves the previous
output untouched.
"""
import argparse
import csv
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unicodedata
import urllib.request
from datetime import date, datetime, timedelta
from pathlib import Path
from zoneinfo import ZoneInfo

from trends_digest import write_atomically

TREASURY = ("https://home.treasury.gov/resource-center/data-chart-center/interest-rates/"
            "daily-treasury-rates.csv/{year}/all?type=daily_treasury_yield_curve"
            "&field_tdr_date_value={year}&page&_format=csv")
BOI = ("https://edge.boi.org.il/FusionEdgeServer/sdmx/v2/data/dataflow/BOI.STATISTICS/"
       "{flow}?lastNObservations={count}&format=csv")
FRED = "https://fred.stlouisfed.org/graph/fredgraph.csv?id={series}&cosd={start}"
GOLD = "https://api.gold-api.com/price/XAU"
EFFR = "https://markets.newyorkfed.org/api/rates/unsecured/effr/last/1.json"

TZ = ZoneInfo("Asia/Jerusalem")
EDITIONS = ("Morning", "Afternoon", "Evening", "Week ahead")
TONES = ("RATES UP", "RATES DOWN", "RISK ON", "RISK OFF", "QUIET", "MIXED")
# Index = the icon id on the device (src/markets.h Category); 0 is none.
CATEGORIES = ("", "rates", "shekel", "energy", "gold", "fed", "boi", "next")
DEFAULT_MODEL = "claude-haiku-5.5"
# Copilot CLI's smallest allowed cap; a brief costs about half a credit.
MAX_AI_CREDITS = 30
PROMPT = Path(__file__).with_name("markets_prompt.txt")

# Byte limits: the C++ buffer sizes in src/markets.h minus one.
TONE_BYTES, WHEN_BYTES, HEAD_BYTES, BULLET_BYTES = 11, 15, 63, 95
LABEL_BYTES, VALUE_BYTES, NOTE_BYTES = 9, 11, 19
BULLETS, TILES, SPARK = 4, 5, 8
MAX_DIGEST_BYTES = 2048
STATE_VERSION = 1
KEEP = 12          # Observations kept per series.
OLD_DAYS = 5       # A tile older than this many calendar days is marked OLD.
NUMBER = re.compile(r"\d+(?:[.,]\d+)*")
ADVICE = re.compile(r"\b(buy|buying|sell|selling|should|recommend\w*|advice|advis\w*)\b", re.I)
TYPOGRAPHY = str.maketrans({"\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"',
                            "\u2013": "-", "\u2014": "-", "\u2212": "-", "\u2026": "..."})

# Central-bank decisions, Israel time. Fixed lists: extend them each year from
# https://www.boi.org.il/en/bank-of-israel/interest-rate-announcement-dates-2027-2028/
# and https://www.federalreserve.gov/monetarypolicy/fomccalendars.htm (statement at 14:00 ET).
BOI_DECISIONS = ("2027-01-04", "2027-02-22", "2027-04-05", "2027-05-24", "2027-07-05",
                 "2027-08-18", "2027-09-27", "2027-11-22", "2028-01-03", "2028-02-21",
                 "2028-04-03")
FOMC_DECISIONS = ("2027-01-27", "2027-03-17", "2027-04-28", "2027-06-09", "2027-07-28",
                  "2027-09-15", "2027-10-27", "2027-11-17", "2028-01-26")


def fetch(url, attempts=3):
    # FRED stalls requests that carry no Accept header.
    request = urllib.request.Request(url, headers={"User-Agent": "xteink-x3-dashboard/1.0",
                                                   "Accept": "*/*"})
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                return response.read().decode("utf-8")
        except Exception:
            if attempt + 1 == attempts:
                raise
            time.sleep(5)


# --- Parsing (pure) ---------------------------------------------------------

def treasury_rows(text):
    """[date, 2-year, 10-year] rows, oldest first."""
    rows = []
    for row in csv.DictReader(io.StringIO(text)):
        try:
            when = datetime.strptime(row["Date"], "%m/%d/%Y").date().isoformat()
            rows.append([when, float(row["2 Yr"]), float(row["10 Yr"])])
        except (KeyError, TypeError, ValueError):
            continue
    return sorted(rows)


def boi_rows(text):
    rows = []
    for row in csv.DictReader(io.StringIO(text)):
        try:
            date.fromisoformat(row["TIME_PERIOD"])
            rows.append([row["TIME_PERIOD"], float(row["OBS_VALUE"])])
        except (KeyError, TypeError, ValueError):
            continue
    return sorted(rows)


def fred_rows(text):
    rows = []
    for line in text.splitlines()[1:]:
        when, _, value = line.partition(",")
        try:
            date.fromisoformat(when)
            rows.append([when, float(value)])
        except ValueError:
            continue  # "." marks a day without a value.
    return sorted(rows)


def gold_quote(payload):
    data = json.loads(payload)
    price = float(data["price"])
    at = datetime.fromisoformat(data["updatedAt"].replace("Z", "+00:00")).astimezone(TZ)
    if not price > 0:
        raise ValueError("gold price")
    return [at.date().isoformat(), round(price, 2)]


def effr_rate(payload):
    rate = json.loads(payload)["refRates"][0]
    return {"date": rate["effectiveDate"], "rate": float(rate["percentRate"]),
            "low": float(rate["targetRateFrom"]), "high": float(rate["targetRateTo"])}


def collect(local):
    """Each source on its own; a failure leaves it out (None)."""
    sources = {}

    def attempt(name, read):
        try:
            sources[name] = read()
        except Exception as error:
            sources[name] = None
            print(f"::warning::markets: {name} unavailable: {error}", file=sys.stderr)

    def treasury():
        rows = treasury_rows(fetch(TREASURY.format(year=local.year)))
        if len(rows) < SPARK:  # Early January: add December.
            rows = treasury_rows(fetch(TREASURY.format(year=local.year - 1))) + rows
        if not rows:
            raise ValueError("no rows")
        return rows[-KEEP:]

    def boi(flow, count):
        rows = boi_rows(fetch(BOI.format(flow=flow, count=count)))
        if not rows:
            raise ValueError("no rows")
        return rows

    def brent():
        start = (local.date() - timedelta(days=40)).isoformat()
        rows = fred_rows(fetch(FRED.format(series="DCOILBRENTEU", start=start)))
        if not rows:
            raise ValueError("no rows")
        return rows[-KEEP:]

    attempt("treasury", treasury)
    attempt("usd_ils", lambda: boi("EXR/1.0/RER_USD_ILS", KEEP))
    attempt("boi_rate", lambda: boi("BR/1.0/MNT_RIB_BOI_D", 1))
    attempt("brent", brent)
    attempt("gold", lambda: gold_quote(fetch(GOLD)))
    attempt("effr", lambda: effr_rate(fetch(EFFR)))
    return sources


def merge(sources, previous):
    """New series where a source answered, else the previous run's."""
    series = {}
    for name in ("treasury", "usd_ils", "boi_rate", "brent", "effr"):
        value = sources.get(name)
        series[name] = value if value else previous.get(name)
    gold = {when: price for when, price in previous.get("gold") or []}
    if sources.get("gold"):
        when, price = sources["gold"]
        gold[when] = price
    series["gold"] = [[when, gold[when]] for when in sorted(gold)][-KEEP:]
    return series


# --- Facts and formatting (pure) ------------------------------------------

def short_date(iso):
    day = date.fromisoformat(iso)
    return f"{day:%b} {day.day}"


def signed(number, unit):
    return f"0{unit}" if number == 0 else f"{number:+d}{unit}"


def fmt_value(kind, value):
    return {"yield": lambda: f"{value:.2f}%", "bp": lambda: signed(int(value), " bp"),
            "fx": lambda: f"{value:.3f}", "usd": lambda: f"${value:,.2f}",
            "usd0": lambda: f"${value:,.0f}"}[kind]()


def fmt_change(kind, new, old):
    if kind == "yield":
        return signed(round((new - old) * 100), " bp")
    if kind == "bp":
        return signed(int(new - old), " bp")
    percent = (new / old - 1) * 100 if old else 0
    text = f"{percent:+.1f}%"
    return "0.0%" if text in ("+0.0%", "-0.0%") else text


# name -> (series key, column, kind, tile label, description for the AI)
ITEMS = {
    "us_10y": ("treasury", 2, "yield", "US 10Y", "U.S. 10-year Treasury yield"),
    "us_2y": ("treasury", 1, "yield", None, "U.S. 2-year Treasury yield"),
    "spread": ("spread", 1, "bp", "10Y-2Y", "U.S. 10-year minus 2-year spread"),
    "usd_ils": ("usd_ils", 1, "fx", "USD/ILS", "USD/ILS Bank of Israel representative rate"),
    "brent": ("brent", 1, "usd", "BRENT", "Brent crude oil, dollars a barrel"),
    "gold": ("gold", 1, "usd0", "GOLD", "Gold, dollars an ounce"),
}


def points(series, name):
    key, column, *_ = ITEMS[name]
    if key == "spread":
        return [(row[0], round((row[2] - row[1]) * 100)) for row in series.get("treasury") or []]
    return [(row[0], row[column]) for row in series.get(key) or []]


def latest_values(series):
    return {name: values[-1][1] for name in ITEMS if (values := points(series, name))}


def old(iso, today):
    return (today - date.fromisoformat(iso)).days > OLD_DAYS


def next_event(local):
    events = [(datetime.fromisoformat(f"{day}T16:00").replace(tzinfo=TZ),
               "Bank of Israel rate decision") for day in BOI_DECISIONS]
    events += [(datetime.fromisoformat(f"{day}T14:00").replace(
                    tzinfo=ZoneInfo("America/New_York")).astimezone(TZ),
                "Fed rate decision") for day in FOMC_DECISIONS]
    upcoming = sorted(event for event in events if event[0] > local)
    if not upcoming:
        print("::warning::markets: no central-bank dates left; extend the calendar",
              file=sys.stderr)
        return None
    when, name = upcoming[0]
    return {"name": name, "when": f"{when:%a %b} {when.day}, {when:%H:%M}",
            "in_days": (when.date() - local.date()).days}


def make_facts(series, previous_brief, local, edition):
    today = local.date()
    items = {}
    before = (previous_brief or {}).get("values") or {}
    for name, (_, _, kind, _, description) in ITEMS.items():
        values = points(series, name)
        if not values:
            continue
        when, value = values[-1]
        item = {"name": description, "value": fmt_value(kind, value), "as_of": short_date(when)}
        if len(values) > 1:
            item["change"] = fmt_change(kind, value, values[-2][1])
            item["change_since"] = short_date(values[-2][0])
        if len(values) > 5:
            item["change_5_observations"] = fmt_change(kind, value, values[-6][1])
        if name in before:
            item["since_last_brief"] = fmt_change(kind, value, before[name])
        if old(when, today):
            item["old"] = True
        items[name] = item
    if series.get("effr"):
        effr = series["effr"]
        items["fed"] = {"name": "Fed funds target range",
                        "value": f"{effr['low']:.2f}-{effr['high']:.2f}%",
                        "effective_rate": f"{effr['rate']:.2f}%", "as_of": short_date(effr["date"])}
    if series.get("boi_rate"):
        when, value = series["boi_rate"][-1]
        items["boi"] = {"name": "Bank of Israel policy rate", "value": f"{value:.2f}%",
                        "as_of": short_date(when)}
    facts = {"now": f"{local:%a %b} {local.day}, {local:%H:%M} Israel time",
             "edition": EDITIONS[edition], "items": items}
    if previous_brief:
        facts["previous_brief"] = previous_brief.get("when", "")
    event = next_event(local)
    if event:
        facts["next_event"] = event
    return facts


def sparkline(values):
    values = values[-SPARK:]
    if len(values) < 2:
        return ""
    low, high = min(values), max(values)
    scaled = [50 if high == low else round((v - low) / (high - low) * 99) for v in values]
    return "".join(f"{v:02d}" for v in scaled)


def tiles(series, local):
    result = []
    for name, (_, _, kind, label, _) in ITEMS.items():
        if not label:
            continue
        values = points(series, name)
        if not values:
            result.append(dict(label=label, value="--", note="no data", old=0, spark=""))
            continue
        when, value = values[-1]
        stale = old(when, local.date())
        change = fmt_change(kind, value, values[-2][1]) if len(values) > 1 else ""
        note = f"{short_date(when)}  OLD" if stale else f"{change}  {short_date(when)}".strip()
        result.append(dict(label=label, value=fmt_value(kind, value), note=note,
                           old=int(stale), spark=sparkline([v for _, v in values])))
    return result


# --- Brief windows (pure) ---------------------------------------------------

def edition_at(local):
    """Morning 07-16 Sun-Fri, afternoon 16-21 and evening 21-24 Mon-Fri,
    week ahead 21-24 Saturday; None outside them."""
    weekday, hour = local.weekday(), local.hour
    if 7 <= hour < 16:
        return 0 if weekday != 5 else None
    if 16 <= hour < 21:
        return 1 if weekday <= 4 else None
    if hour >= 21:
        return 2 if weekday <= 4 else 3 if weekday == 5 else None
    return None


def window_key(local):
    edition = edition_at(local)
    return None if edition is None else f"{local:%Y-%m-%d}-{edition}"


def hours(local, step):
    at = local.replace(minute=0, second=0, microsecond=0)
    for _ in range(24 * 8):
        at += timedelta(hours=step)
        yield at


def next_brief(local):
    """The :52 run that starts the next window, as the device shows it."""
    current = window_key(local)
    for at in hours(local, 1):
        if window_key(at) not in (None, current):
            at = at.replace(minute=52)
            return f"{at:%H:%M}" if at.date() == local.date() else f"{at:%a %H:%M}"
    return ""


def latest_edition(local):
    if edition_at(local) is not None:
        return edition_at(local)
    return next(edition_at(at) for at in hours(local, -1) if edition_at(at) is not None)


def brief_due(state, local):
    key = window_key(local)
    brief = state.get("brief")
    return key is not None and (not brief or brief.get("key") != key)


# --- Brief text (pure) ------------------------------------------------------

def drawable(text):
    text = unicodedata.normalize("NFKC", str(text).translate(TYPOGRAPHY)).strip()
    if any(not 32 <= ord(c) < 127 for c in text):
        raise ValueError(f"undrawable text: {text!r}")
    return " ".join(text.split())


def bounded(text, limit):
    text = text.encode("ascii", "ignore").decode()
    return text if len(text) <= limit else text[:limit - 3].rstrip() + "..."


def validate(reply, facts):
    """The AI's JSON reply as {tone, head, bullets}, or ValueError."""
    if not reply or "{" not in reply:
        raise ValueError("no JSON in the reply")
    data = json.loads(reply[reply.index("{"):reply.rindex("}") + 1])
    tone = drawable(data.get("tone", "")).upper()
    if tone not in TONES:
        raise ValueError(f"unknown tone {tone!r}")
    head = drawable(data.get("head", ""))
    if not head or len(head) > HEAD_BYTES:
        raise ValueError("headline missing or too long")
    raw = data.get("bullets")
    if not isinstance(raw, list) or len(raw) != BULLETS:
        raise ValueError("need exactly four bullets")
    bullets = []
    for bullet in raw:
        cat = str(bullet.get("cat", "")).strip().lower() if isinstance(bullet, dict) else ""
        text = drawable(bullet.get("text", "")) if isinstance(bullet, dict) else ""
        if cat not in CATEGORIES[1:] or not text or len(text) > BULLET_BYTES:
            raise ValueError(f"bad bullet {bullet!r}")
        bullets.append([cat, text])
    allowed = {n.replace(",", "") for n in NUMBER.findall(json.dumps(facts))}
    for text in [head] + [text for _, text in bullets]:
        unknown = [n for n in NUMBER.findall(text) if n.replace(",", "") not in allowed]
        if unknown:
            raise ValueError(f"numbers not in the facts: {unknown} in {text!r}")
        if ADVICE.search(text):
            raise ValueError(f"advice wording: {text!r}")
    return {"tone": tone, "head": head, "bullets": bullets}


def auto_brief(facts):
    """Template text from the same facts, used whenever the AI's isn't."""
    items, lines = facts["items"], []

    def stamp(item):
        return f"as of {item['as_of']}" if item.get("old") else item["as_of"]

    if "us_10y" in items:
        ten = items["us_10y"]
        two = f"; 2-year {items['us_2y']['value']}" if "us_2y" in items else ""
        lines.append(("rates", f"10-year {ten['value']} ({ten.get('change', 'n/a')}, "
                               f"{ten['as_of']}){two}."))
    if "usd_ils" in items:
        ils = items["usd_ils"]
        lines.append(("shekel", f"USD/ILS fixing {ils['value']} on {ils['as_of']} "
                                f"({ils.get('change', 'n/a')})."))
    if "brent" in items:
        oil = items["brent"]
        lines.append(("energy", f"Brent {oil['value']} {stamp(oil)} ({oil.get('change', 'n/a')})."))
    if "gold" in items:
        gold = items["gold"]
        lines.append(("gold", f"Gold {gold['value']} {stamp(gold)} ({gold.get('change', 'n/a')})."))
    if "fed" in items and "boi" in items:
        lines.append(("fed", f"Fed target {items['fed']['value']}; Bank of Israel "
                             f"{items['boi']['value']}."))
    event = facts.get("next_event")
    bullets = lines[:BULLETS - 1] if event else lines[:BULLETS]
    if event:
        bullets.append(("next", f"Next: {event['name']}, {event['when']}."))
    if "us_10y" in items and "spread" in items:
        head = f"U.S. 10-year {items['us_10y']['value']}, spread {items['spread']['value']}"
    elif bullets:
        head = bullets[0][1].rstrip(".")
    else:
        head = "Market data unavailable"
    return {"tone": "", "head": bounded(head, HEAD_BYTES),
            "bullets": [[cat, bounded(text, BULLET_BYTES)] for cat, text in bullets]}


def prompt(facts, template):
    return (template.replace("{edition}", facts["edition"])
            .replace("{tones}", ", ".join(TONES))
            .replace("{categories}", ", ".join(CATEGORIES[1:]))
            .replace("{facts}", json.dumps(facts, indent=1)))


# --- Digest (pure) ----------------------------------------------------------

def build(series, brief, local, generated):
    result = {"v": 1, "generated": generated, "edition": brief["edition"], "ai": brief["ai"],
              "tone": bounded(brief["tone"], TONE_BYTES),
              "when": bounded(brief["when"], WHEN_BYTES),
              "next": bounded(next_brief(local), WHEN_BYTES),
              "head": bounded(brief["head"], HEAD_BYTES)}
    for i, (cat, text) in enumerate(brief["bullets"][:BULLETS]):
        result[f"b{i}_cat"] = CATEGORIES.index(cat)
        result[f"b{i}"] = bounded(text, BULLET_BYTES)
    for i, tile in enumerate(tiles(series, local)):
        result.update({f"t{i}_label": bounded(tile["label"], LABEL_BYTES),
                       f"t{i}_val": bounded(tile["value"], VALUE_BYTES),
                       f"t{i}_note": bounded(tile["note"], NOTE_BYTES),
                       f"t{i}_old": tile["old"], f"t{i}_spark": tile["spark"]})
    encoded = json.dumps(result, separators=(",", ":")) + "\n"
    if len(encoded.encode("utf-8")) > MAX_DIGEST_BYTES:
        raise ValueError("Markets digest exceeds size limit")
    return encoded


def run(now, state, sources, ai=None, template=""):
    """The digest text and the new state. `ai` maps a prompt to the model's
    reply (or None); it is called only when a brief window starts."""
    local = datetime.fromtimestamp(now, TZ)
    series = merge(sources, state.get("series") or {})
    if not latest_values(series):
        raise ValueError("no market data at all")
    brief = state.get("brief")
    due = brief_due(state, local)
    if due or not brief or not brief.get("ai"):
        edition = latest_edition(local) if due or not brief else brief["edition"]
        facts = make_facts(series, brief if due else (brief or {}).get("previous"), local, edition)
        text, used_ai = None, 0
        if due and ai:
            try:
                text = validate(ai(prompt(facts, template)), facts)
                used_ai = 1
            except (ValueError, TypeError, AttributeError, json.JSONDecodeError) as error:
                print(f"::warning::markets: AI brief rejected ({error}); using AUTO",
                      file=sys.stderr)
        text = text or auto_brief(facts)
        if due or not brief:
            brief = {"key": window_key(local) or "", "edition": edition, "at": now,
                     "when": f"{local:%a %H:%M}", "values": latest_values(series),
                     "previous": {key: (brief or {}).get(key) for key in ("when", "values")}}
        brief.update(text, ai=used_ai)
    digest = build(series, brief, local, now)
    return digest, {"v": STATE_VERSION, "series": series, "brief": brief}


# --- I/O ----------------------------------------------------------------------

def ask_copilot(text, model):
    binary = shutil.which("copilot")
    if not binary:
        print("::warning::markets: Copilot CLI not installed", file=sys.stderr)
        return None
    with tempfile.TemporaryDirectory() as empty:
        usage = os.path.join(empty, "usage.json")
        # No tools, MCP servers or instructions: the reply is text only.
        command = [binary, "-p", text, "-s", "--no-custom-instructions",
                   "--disable-builtin-mcps", "--no-ask-user", "--available-tools",
                   "--model", model, "--max-ai-credits", str(MAX_AI_CREDITS),
                   "--usage-output-file", usage]
        try:
            result = subprocess.run(command, cwd=empty, capture_output=True, text=True,
                                    timeout=300)
        except (OSError, subprocess.TimeoutExpired) as error:
            print(f"::warning::markets: Copilot CLI failed: {error}", file=sys.stderr)
            return None
        if os.path.exists(usage):
            with open(usage, encoding="utf-8") as stats:
                print(f"Copilot usage: {stats.read().strip()}", file=sys.stderr)
        if result.returncode:
            print(f"::warning::markets: Copilot CLI exited {result.returncode}: "
                  f"{result.stderr.strip()[-500:]}", file=sys.stderr)
            return None
        print(f"Copilot reply: {result.stdout.strip()}", file=sys.stderr)
        return result.stdout


def load_state(path):
    try:
        with open(path, encoding="utf-8") as source:
            state = json.load(source)
        return state if isinstance(state, dict) and state.get("v") == STATE_VERSION else {}
    except (OSError, ValueError):
        return {}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="site/markets.json")
    parser.add_argument("--state")
    parser.add_argument("--ai", action="store_true", help="ask Copilot when a brief is due")
    parser.add_argument("--due", action="store_true", help="print whether a brief is due")
    parser.add_argument("--model", default=os.environ.get("MARKETS_MODEL") or DEFAULT_MODEL)
    args = parser.parse_args()
    state_path = args.state or os.path.join(os.path.dirname(args.output) or ".",
                                            "markets-state.json")
    state = load_state(state_path)
    now = int(time.time())
    if args.due:
        print("true" if brief_due(state, datetime.fromtimestamp(now, TZ)) else "false")
        return
    try:
        sources = collect(datetime.fromtimestamp(now, TZ))
        ai = (lambda text: ask_copilot(text, args.model)) if args.ai else None
        digest, new_state = run(now, state, sources, ai, PROMPT.read_text(encoding="utf-8"))
        write_atomically(args.output, digest)
        write_atomically(state_path, json.dumps(new_state, separators=(",", ":")) + "\n")
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"Markets digest: {error}\n")
    print(digest, end="")


if __name__ == "__main__":
    main()
