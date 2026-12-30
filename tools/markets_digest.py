"""Build markets.json, the X3 Markets brief: an edition label, a headline, four
bullets and five number tiles with sparklines.

Every hour Python fetches and formats every number from keyless sources
(U.S. Treasury, Bank of Israel, FRED, NY Fed, gold-api.com, Coin Metrics) for
the tile catalog ITEMS. A few times a day, at the start of each brief window in
markets_config.json (Israel time), GitHub Copilot CLI writes the headline and
bullets from those facts and picks the tiles shown after the config's "always"
ones. The text and the pick are kept until the next brief while the values keep
updating. Copilot never supplies numbers: validate() rejects any number not
found in the facts, advice words, text the device can't draw and unknown tiles;
auto_brief() then writes plain text from templates (marked AUTO on the device)
and the config's "auto" tiles fill in. Device parsing is fixed-size
(src/markets.h).

markets-state.json keeps each series (so a failed source keeps its last
values, and live quotes build a daily history) and the current brief with the
values it was written from ("since last brief").

Usage: python tools/markets_digest.py --output site/markets.json
       [--state site/markets-state.json] [--config tools/markets_config.json]
       [--ai] [--due]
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
from datetime import date, datetime, timedelta, timezone
from pathlib import Path
from urllib.error import HTTPError
from zoneinfo import ZoneInfo

from trends_digest import write_atomically

TREASURY = ("https://home.treasury.gov/resource-center/data-chart-center/interest-rates/"
            "daily-treasury-rates.csv/{year}/all?type=daily_treasury_yield_curve"
            "&field_tdr_date_value={year}&page&_format=csv")
BOI = ("https://edge.boi.org.il/FusionEdgeServer/sdmx/v2/data/dataflow/BOI.STATISTICS/"
       "{flow}?lastNObservations={count}&format=csv")
# One series per request: with several ids FRED ignores the start date.
FRED = "https://fred.stlouisfed.org/graph/fredgraph.csv?id={series}&cosd={start}"
GOLD_API = "https://api.gold-api.com/price/{symbol}"
EFFR = "https://markets.newyorkfed.org/api/rates/unsecured/effr/last/{count}.json"
COINS = ("https://community-api.coinmetrics.io/v4/timeseries/asset-metrics?assets={assets}"
         "&metrics=ReferenceRateUSD&frequency={frequency}&start_time={start}&page_size=100")

TZ = ZoneInfo("Asia/Jerusalem")
DAYS = ("Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun")
EDITIONS = ("Morning", "Afternoon", "Evening", "Week ahead")
TONES = ("RATES UP", "RATES DOWN", "RISK ON", "RISK OFF", "QUIET", "MIXED")
# Index = the badge id on the device (src/markets.h Category); 0 is none.
CATEGORIES = ("", "rates", "shekel", "energy", "metals", "fed", "boi", "next", "crypto",
              "economy", "risk", "fx")
DEFAULT_MODEL = "claude-haiku-5.5"
# Copilot CLI's smallest allowed cap; a brief costs about half a credit.
MAX_AI_CREDITS = 30
HERE = Path(__file__).resolve().parent
PROMPT = HERE / "markets_prompt.txt"
CONFIG = HERE / "markets_config.json"

# Byte limits: the C++ buffer sizes in src/markets.h minus one.
TONE_BYTES, WHEN_BYTES, HEAD_BYTES, BULLET_BYTES = 11, 15, 63, 95
LABEL_BYTES, VALUE_BYTES, NOTE_BYTES = 9, 11, 19
BULLETS, TILES, SPARK = 4, 5, 8
MAX_DIGEST_BYTES = 2048
STATE_VERSION = 2
KEEP = 12  # Observations kept per series.
# A tile older than this many calendar days is marked OLD, by frequency.
OLD_DAYS = {"d": 5, "w": 14, "m": 80}
NUMBER = re.compile(r"\d+(?:[.,]\d+)*")
ADVICE = re.compile(r"\b(buy|buying|sell|selling|should|recommend\w*|advice|advis\w*)\b", re.I)
TYPOGRAPHY = str.maketrans({"\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"',
                            "\u2013": "-", "\u2014": "-", "\u2212": "-", "\u2026": "..."})

# The tile catalog: id -> (group, label, format, frequency, source, description).
# Sources: treasury:<CSV column>, spread, boi:<SDMX flow>, fred:<series>,
# fred_yoy:<series> (change over 12 months, %), fred_diff:<series> (monthly
# change), gold:<gold-api symbol>, crypto:<Coin Metrics asset>, effr, effr_range.
ITEMS = {
    "us_3m": ("rates", "US 3M", "yield", "d", "treasury:3 Mo", "U.S. 3-month Treasury bill yield"),
    "us_2y": ("rates", "US 2Y", "yield", "d", "treasury:2 Yr", "U.S. 2-year Treasury yield"),
    "us_10y": ("rates", "US 10Y", "yield", "d", "treasury:10 Yr", "U.S. 10-year Treasury yield"),
    "us_30y": ("rates", "US 30Y", "yield", "d", "treasury:30 Yr", "U.S. 30-year Treasury yield"),
    "spread": ("rates", "10Y-2Y", "bp", "d", "spread", "U.S. 10-year minus 2-year spread"),
    "fed_range": ("central_banks", "FED RANGE", "range", "d", "effr_range",
                  "Fed funds target range"),
    "fed_rate": ("central_banks", "FED EFF", "yield", "d", "effr", "Fed funds effective rate"),
    "boi_rate": ("central_banks", "BOI RATE", "yield", "d", "boi:BR/1.0/MNT_RIB_BOI_D",
                 "Bank of Israel policy rate"),
    "usd_ils": ("currencies", "USD/ILS", "fx", "d", "boi:EXR/1.0/RER_USD_ILS",
                "USD/ILS Bank of Israel representative rate"),
    "eur_ils": ("currencies", "EUR/ILS", "fx", "d", "boi:EXR/1.0/RER_EUR_ILS",
                "EUR/ILS Bank of Israel representative rate"),
    "usd_jpy": ("currencies", "USD/JPY", "num2", "d", "fred:DEXJPUS", "Japanese yen per dollar"),
    "usd_index": ("currencies", "USD INDEX", "num2", "d", "fred:DTWEXBGS",
                  "Broad U.S. dollar index (Federal Reserve)"),
    "brent": ("energy", "BRENT", "usd", "d", "fred:DCOILBRENTEU",
              "Brent crude oil, dollars a barrel"),
    "wti": ("energy", "WTI", "usd", "d", "fred:DCOILWTICO", "WTI crude oil, dollars a barrel"),
    "nat_gas": ("energy", "NAT GAS", "usd", "d", "fred:DHHNGSP",
                "Henry Hub natural gas, dollars per million Btu"),
    "gasoline": ("energy", "GASOLINE", "usd", "w", "fred:GASREGW",
                 "U.S. regular gasoline, dollars a gallon (weekly)"),
    "gold": ("metals", "GOLD", "usd0", "d", "gold:XAU", "Gold, dollars an ounce"),
    "silver": ("metals", "SILVER", "usd", "d", "gold:XAG", "Silver, dollars an ounce"),
    "platinum": ("metals", "PLATINUM", "usd0", "d", "gold:XPT", "Platinum, dollars an ounce"),
    "copper": ("metals", "COPPER", "usd", "d", "gold:HG", "Copper, dollars a pound"),
    "bitcoin": ("crypto", "BITCOIN", "usd0", "d", "crypto:btc", "Bitcoin, dollars"),
    "ether": ("crypto", "ETHER", "usd0", "d", "crypto:eth", "Ether, dollars"),
    "solana": ("crypto", "SOLANA", "usd", "d", "crypto:sol", "Solana, dollars"),
    "cpi": ("economy", "CPI Y/Y", "pct1", "m", "fred_yoy:CPIAUCSL",
            "U.S. consumer prices, change over 12 months"),
    "unemployment": ("economy", "JOBLESS", "pct1", "m", "fred:UNRATE",
                     "U.S. unemployment rate"),
    "payrolls": ("economy", "PAYROLLS", "kdelta", "m", "fred_diff:PAYEMS",
                 "U.S. nonfarm jobs added in the month, thousands"),
    "claims": ("economy", "CLAIMS", "k", "w", "fred:ICSA", "U.S. weekly initial jobless claims"),
    "fed_assets": ("economy", "FED ASSET", "trn", "w", "fred:WALCL",
                   "Federal Reserve total assets (balance sheet)"),
    "vix": ("risk", "VIX", "num2", "d", "fred:VIXCLS", "Cboe VIX volatility index"),
    "breakeven": ("risk", "BREAKEVEN", "yield", "d", "fred:T10YIE",
                  "U.S. 10-year breakeven inflation rate"),
    "nfci": ("risk", "NFCI", "idx", "w", "fred:NFCI",
             "Chicago Fed financial conditions index (below 0 = looser than average)"),
    "stress": ("risk", "STRESS", "idx", "w", "fred:STLFSI4",
               "St. Louis Fed financial stress index (0 = normal)"),
    "sofr": ("risk", "SOFR", "yield", "d", "fred:SOFR", "Secured overnight financing rate"),
}
GROUPS = tuple(dict.fromkeys(item[0] for item in ITEMS.values()))

# Central-bank decisions, Israel time. Fixed lists: extend them each year from
# https://www.boi.org.il/en/bank-of-israel/interest-rate-announcement-dates-2027-2028/
# and https://www.federalreserve.gov/monetarypolicy/fomccalendars.htm (statement at 14:00 ET).
BOI_DECISIONS = ("2027-01-04", "2027-02-22", "2027-04-05", "2027-05-24", "2027-07-05",
                 "2027-08-18", "2027-09-27", "2027-11-22", "2028-01-03", "2028-02-21",
                 "2028-04-03")
FOMC_DECISIONS = ("2027-01-27", "2027-03-17", "2027-04-28", "2027-06-09", "2027-07-28",
                  "2027-09-15", "2027-10-27", "2027-11-17", "2028-01-26")


# --- Configuration ------------------------------------------------------------

def load_config(path=CONFIG):
    with open(path, encoding="utf-8") as source:
        config = json.load(source)
    for window in config.get("schedule", []):
        if (window.get("edition") not in EDITIONS or not window.get("days")
                or any(day not in DAYS for day in window["days"])
                or not 0 <= window.get("from", -1) < window.get("to", -1) <= 24):
            raise ValueError(f"markets config: bad schedule window {window}")
    for key in ("always", "auto"):
        unknown = [tile for tile in config.get(key, []) if tile not in ITEMS]
        if unknown:
            raise ValueError(f"markets config: unknown {key} tiles {unknown}")
    if len(config.get("always", [])) > TILES:
        raise ValueError(f"markets config: at most {TILES} always tiles")
    unknown = [group for group in config.get("groups", []) if group not in GROUPS]
    if unknown:
        raise ValueError(f"markets config: unknown groups {unknown}")
    return {"schedule": config.get("schedule", []),
            "always": list(dict.fromkeys(config.get("always", []))),
            "auto": list(dict.fromkeys(config.get("auto", []))),
            "groups": config.get("groups", list(GROUPS))}


def wanted(config):
    """Ids to fetch: Copilot's groups plus the always and auto tiles."""
    return [name for name, item in ITEMS.items() if item[0] in config["groups"]
            or name in config["always"] or name in config["auto"]]


# --- Fetching -------------------------------------------------------------------

def fetch(url, attempts=2):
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


def treasury_rows(text, column):
    rows = []
    for row in csv.DictReader(io.StringIO(text)):
        try:
            when = datetime.strptime(row["Date"], "%m/%d/%Y").date().isoformat()
            if column == "spread":
                rows.append([when, round((float(row["10 Yr"]) - float(row["2 Yr"])) * 100)])
            else:
                rows.append([when, float(row[column])])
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


def fred_rows(text, mode="fred"):
    rows = []
    for line in text.splitlines()[1:]:
        when, _, value = line.partition(",")
        try:
            date.fromisoformat(when)
            rows.append([when, float(value)])
        except ValueError:
            continue  # "." marks a day without a value.
    rows.sort()
    if mode == "fred_yoy":
        by_date = dict(map(tuple, rows))
        return [[when, round((value / by_date[year_ago] - 1) * 100, 1)] for when, value in rows
                if (year_ago := f"{int(when[:4]) - 1}{when[4:]}") in by_date]
    if mode == "fred_diff":
        def month_before(when):
            year, month = int(when[:4]), int(when[5:7])
            return f"{year - (month == 1)}-{(month - 2) % 12 + 1:02d}-01"
        by_date = dict(map(tuple, rows))
        return [[when, round(value - by_date[month_before(when)])] for when, value in rows
                if month_before(when) in by_date]
    return rows


def gold_quote(payload):
    data = json.loads(payload)
    price = float(data["price"])
    at = datetime.fromisoformat(data["updatedAt"].replace("Z", "+00:00")).astimezone(TZ)
    if not price > 0:
        raise ValueError("price")
    return [[at.date().isoformat(), round(price, 2)]]


def effr_rows(payload):
    rates = json.loads(payload)["refRates"]
    rate = sorted([r["effectiveDate"], float(r["percentRate"])] for r in rates)
    target = sorted([r["effectiveDate"], float(r["targetRateFrom"]), float(r["targetRateTo"])]
                    for r in rates)
    return {"fed_rate": rate, "fed_range": target}


def coin_rows(daily, latest, assets):
    """Daily reference rates with today's point replaced by the latest hourly one."""
    rows = {asset: {} for asset in assets}
    for payload in (daily, latest):
        for point in sorted(json.loads(payload)["data"], key=lambda p: p["time"]):
            if point["asset"] in rows:
                when = datetime.fromisoformat(point["time"][:19] + "+00:00").astimezone(TZ)
                rows[point["asset"]][when.date().isoformat()] = float(point["ReferenceRateUSD"])
    return {asset: [[when, round(value, 2)] for when, value in sorted(points.items())]
            for asset, points in rows.items()}


def collect(local, config):
    """{id: rows} for every wanted tile that could be fetched. A source family
    whose host is unreachable is skipped for the rest of the run."""
    names = wanted(config)
    sources, down = {}, set()

    def attempt(family, read):
        if family in down:
            return
        try:
            for name, rows in read().items():
                if rows:
                    sources[name] = rows[-KEEP:]
        except Exception as error:
            if not isinstance(error, (HTTPError, ValueError, KeyError)):
                down.add(family)
            print(f"::warning::markets: {family} unavailable: {error}", file=sys.stderr)

    def source(name):
        return ITEMS[name][4].partition(":")

    treasury = [name for name in names if source(name)[0] in ("treasury", "spread")]
    if treasury:
        def read_treasury():
            text = fetch(TREASURY.format(year=local.year))
            if len(treasury_rows(text, "10 Yr")) < SPARK:  # Early January: add December.
                text = fetch(TREASURY.format(year=local.year - 1)) + "\n" + text
            return {name: treasury_rows(text, source(name)[2] or "spread") for name in treasury}
        attempt("treasury", read_treasury)
    for name in names:
        kind, _, key = source(name)
        if kind == "boi":
            attempt("boi", lambda name=name, key=key: {name: boi_rows(fetch(
                BOI.format(flow=key, count=KEEP)))})
        elif kind.startswith("fred"):
            back = {"d": 40, "w": 120, "m": 790}[ITEMS[name][3]]
            start = (local.date() - timedelta(days=back)).isoformat()
            attempt("fred", lambda name=name, key=key, kind=kind, start=start: {
                name: fred_rows(fetch(FRED.format(series=key, start=start)), kind)})
        elif kind == "gold":
            attempt("gold-api", lambda name=name, key=key: {
                name: gold_quote(fetch(GOLD_API.format(symbol=key)))})
    if {"fed_rate", "fed_range"} & set(names):
        attempt("nyfed", lambda: effr_rows(fetch(EFFR.format(count=KEEP))))
    coins = {source(name)[2]: name for name in names if source(name)[0] == "crypto"}
    if coins:
        def read_coins():
            utc = local.astimezone(timezone.utc)
            assets = ",".join(coins)
            daily = fetch(COINS.format(assets=assets, frequency="1d",
                                       start=(utc - timedelta(days=KEEP)).date().isoformat()))
            latest = fetch(COINS.format(assets=assets, frequency="1h",
                                        start=(utc - timedelta(hours=3)).strftime("%Y-%m-%dT%H:00:00Z")))
            return {coins[asset]: rows for asset, rows in coin_rows(daily, latest, coins).items()}
        attempt("coinmetrics", read_coins)
    return sources


def merge(sources, previous):
    """Each series updated by date with what was fetched; a missing source
    keeps the previous run's rows."""
    series = {}
    for name in ITEMS:
        rows = {row[0]: row for row in (previous.get(name) or []) + (sources.get(name) or [])}
        if rows:
            series[name] = [rows[when] for when in sorted(rows)][-KEEP:]
    return series


# --- Facts and formatting (pure) ------------------------------------------

def day_label(name, iso, long=False):
    day = date.fromisoformat(iso)
    if ITEMS[name][3] == "m":
        return f"{day:%b %Y}" if long else f"{day:%b}"
    return f"{day:%b} {day.day}"


def signed(number, unit):
    return f"0{unit}" if number == 0 else f"{number:+d}{unit}"


def fmt_value(kind, row):
    value = row[-1]
    return {"yield": lambda: f"{value:.2f}%", "pct1": lambda: f"{value:.1f}%",
            "bp": lambda: signed(int(value), " bp"), "fx": lambda: f"{value:.3f}",
            "num2": lambda: f"{value:,.2f}", "idx": lambda: f"{value:+.2f}",
            "usd": lambda: f"${value:,.2f}", "usd0": lambda: f"${value:,.0f}",
            "k": lambda: f"{value / 1000:,.0f}k", "kdelta": lambda: f"{value:+,.0f}k",
            "trn": lambda: f"${value / 1e6:.2f}T",
            "range": lambda: f"{row[1]:.2f}-{row[2]:.2f}%"}[kind]()


def fmt_change(kind, new, old):
    """The change from `old` to `new` as shown, or None where it means nothing."""
    if kind in ("yield", "range"):
        return signed(round((new - old) * 100), " bp")
    if kind == "bp":
        return signed(int(new - old), " bp")
    if kind == "pct1":
        text = f"{new - old:+.1f} pt"
        return "0 pt" if text in ("+0.0 pt", "-0.0 pt") else text
    if kind == "idx":
        text = f"{new - old:+.2f}"
        return "0" if text in ("+0.00", "-0.00") else text
    if kind == "kdelta":
        return None
    percent = (new / old - 1) * 100 if old else 0
    text = f"{percent:+.1f}%"
    return "0.0%" if text in ("+0.0%", "-0.0%") else text


def latest_values(series):
    return {name: rows[-1][-1] for name, rows in series.items()}


def old(name, iso, today):
    return (today - date.fromisoformat(iso)).days > OLD_DAYS[ITEMS[name][3]]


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
    for name, rows in series.items():
        kind, description = ITEMS[name][2], ITEMS[name][5]
        item = {"name": description, "value": fmt_value(kind, rows[-1]),
                "as_of": day_label(name, rows[-1][0], True)}
        if len(rows) > 1 and (change := fmt_change(kind, rows[-1][-1], rows[-2][-1])):
            item["change"] = change
            item["change_since"] = day_label(name, rows[-2][0], True)
        if len(rows) > 5 and (change := fmt_change(kind, rows[-1][-1], rows[-6][-1])):
            item["change_5_observations"] = change
        if name in before and (change := fmt_change(kind, rows[-1][-1], before[name])):
            item["since_last_brief"] = change
        if old(name, rows[-1][0], today):
            item["old"] = True
        items[name] = item
    facts = {"now": f"{local:%a %b} {local.day}, {local:%H:%M} Israel time",
             "edition": EDITIONS[edition], "items": items}
    if previous_brief and previous_brief.get("when"):
        facts["previous_brief"] = previous_brief["when"]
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


def tile_ids(config, picked, series):
    """The five tiles in order: the always ones, Copilot's pick (if any), then
    the auto ones with data. Returns [(id, picked by Copilot)]."""
    chosen = [(name, False) for name in config["always"]]
    for name, ai in [(name, True) for name in picked or []] + \
                    [(name, False) for name in config["auto"] + list(ITEMS)]:
        if len(chosen) == TILES:
            break
        if name in series and all(name != other for other, _ in chosen):
            chosen.append((name, ai))
    return chosen[:TILES]


def tiles(series, chosen, local):
    result = []
    for name, ai in chosen:
        _, label, kind, _, _, _ = ITEMS[name]
        rows = series.get(name)
        if not rows:
            result.append(dict(label=label, value="--", note="no data", old=0, spark="", ai=0))
            continue
        stale = old(name, rows[-1][0], local.date())
        change = fmt_change(kind, rows[-1][-1], rows[-2][-1]) if len(rows) > 1 else None
        when = day_label(name, rows[-1][0])
        note = f"{when}  OLD" if stale else f"{change or ''}  {when}".strip()
        result.append(dict(label=label, value=fmt_value(kind, rows[-1]), note=note,
                           old=int(stale), spark=sparkline([row[-1] for row in rows]),
                           ai=int(ai)))
    return result


# --- Brief windows (pure) ---------------------------------------------------

def edition_at(local, schedule):
    for window in schedule:
        if DAYS[local.weekday()] in window["days"] and window["from"] <= local.hour < window["to"]:
            return EDITIONS.index(window["edition"])
    return None


def window_key(local, schedule):
    edition = edition_at(local, schedule)
    return None if edition is None else f"{local:%Y-%m-%d}-{edition}"


def hours(local, step):
    at = local.replace(minute=0, second=0, microsecond=0)
    for _ in range(24 * 8):
        at += timedelta(hours=step)
        yield at


def next_brief(local, schedule):
    """The :52 run that starts the next window, as the device shows it."""
    current = window_key(local, schedule)
    for at in hours(local, 1):
        if window_key(at, schedule) not in (None, current):
            at = at.replace(minute=52)
            return f"{at:%H:%M}" if at.date() == local.date() else f"{at:%a %H:%M}"
    return ""


def latest_edition(local, schedule):
    for at in [local] + list(hours(local, -1)):
        if edition_at(at, schedule) is not None:
            return edition_at(at, schedule)
    return 0


def brief_due(state, local, schedule):
    key = window_key(local, schedule)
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


def validate(reply, facts, config):
    """The AI's JSON reply as {tone, head, bullets, picked}, or ValueError.
    A wrong tile pick only drops the pick (picked is None)."""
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
    picked = data.get("tiles")
    choices = pick_choices(facts, config)
    need = min(TILES - len(config["always"]), len(choices))
    if (not isinstance(picked, list) or len(picked) != need
            or len(set(map(str, picked))) != need or any(p not in choices for p in picked)):
        print(f"::warning::markets: tile pick {picked!r} rejected; using the auto tiles",
              file=sys.stderr)
        picked = None
    return {"tone": tone, "head": head, "bullets": bullets, "picked": picked}


def pick_choices(facts, config):
    return [name for name in facts["items"]
            if ITEMS[name][0] in config["groups"] and name not in config["always"]]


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
        lines.append(("metals", f"Gold {gold['value']} {stamp(gold)} "
                                f"({gold.get('change', 'n/a')})."))
    if "fed_range" in items and "boi_rate" in items:
        lines.append(("fed", f"Fed target {items['fed_range']['value']}; Bank of Israel "
                             f"{items['boi_rate']['value']}."))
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
    return {"tone": "", "head": bounded(head, HEAD_BYTES), "picked": None,
            "bullets": [[cat, bounded(text, BULLET_BYTES)] for cat, text in bullets]}


def prompt(facts, template, config):
    choices = pick_choices(facts, config)
    need = min(TILES - len(config["always"]), len(choices))
    return (template.replace("{edition}", facts["edition"])
            .replace("{tones}", ", ".join(TONES))
            .replace("{categories}", ", ".join(CATEGORIES[1:]))
            .replace("{tile_count}", str(need))
            .replace("{always}", ", ".join(config["always"]) or "none")
            .replace("{choices}", ", ".join(choices))
            .replace("{facts}", json.dumps(facts, indent=1)))


# --- Digest (pure) ----------------------------------------------------------

def build(series, brief, local, generated, config):
    result = {"v": 1, "generated": generated, "edition": brief["edition"], "ai": brief["ai"],
              "tone": bounded(brief["tone"], TONE_BYTES),
              "when": bounded(brief["when"], WHEN_BYTES),
              "next": bounded(next_brief(local, config["schedule"]), WHEN_BYTES),
              "head": bounded(brief["head"], HEAD_BYTES)}
    for i, (cat, text) in enumerate(brief["bullets"][:BULLETS]):
        result[f"b{i}_cat"] = CATEGORIES.index(cat)
        result[f"b{i}"] = bounded(text, BULLET_BYTES)
    chosen = tile_ids(config, brief.get("picked") if brief["ai"] else None, series)
    for i, tile in enumerate(tiles(series, chosen, local)):
        result.update({f"t{i}_label": bounded(tile["label"], LABEL_BYTES),
                       f"t{i}_val": bounded(tile["value"], VALUE_BYTES),
                       f"t{i}_note": bounded(tile["note"], NOTE_BYTES),
                       f"t{i}_old": tile["old"], f"t{i}_spark": tile["spark"]})
        if tile["ai"]:
            result[f"t{i}_ai"] = 1
    encoded = json.dumps(result, separators=(",", ":")) + "\n"
    if len(encoded.encode("utf-8")) > MAX_DIGEST_BYTES:
        raise ValueError("Markets digest exceeds size limit")
    return encoded


def run(now, state, sources, config, ai=None, template=""):
    """The digest text and the new state. `ai` maps a prompt to the model's
    reply (or None); it is called only when a brief window starts."""
    local = datetime.fromtimestamp(now, TZ)
    schedule = config["schedule"]
    series = merge(sources, state.get("series") or {})
    if not series:
        raise ValueError("no market data at all")
    brief = state.get("brief")
    due = brief_due(state, local, schedule)
    if due or not brief or not brief.get("ai"):
        edition = latest_edition(local, schedule) if due or not brief else brief["edition"]
        facts = make_facts(series, brief if due else (brief or {}).get("previous"), local, edition)
        text, used_ai = None, 0
        if due and ai:
            try:
                text = validate(ai(prompt(facts, template, config)), facts, config)
                used_ai = 1
            except (ValueError, TypeError, AttributeError, json.JSONDecodeError) as error:
                print(f"::warning::markets: AI brief rejected ({error}); using AUTO",
                      file=sys.stderr)
        text = text or auto_brief(facts)
        if due or not brief:
            brief = {"key": window_key(local, schedule) or "", "edition": edition, "at": now,
                     "when": f"{local:%a %H:%M}", "values": latest_values(series),
                     "previous": {key: (brief or {}).get(key) for key in ("when", "values")}}
        brief.update(text, ai=used_ai)
    digest = build(series, brief, local, now, config)
    return digest, {"v": STATE_VERSION, "series": series, "brief": brief}


# --- I/O ----------------------------------------------------------------------

def ask_copilot(text, model, name="markets"):
    binary = shutil.which("copilot")
    if not binary:
        print(f"::warning::{name}: Copilot CLI not installed", file=sys.stderr)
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
            print(f"::warning::{name}: Copilot CLI failed: {error}", file=sys.stderr)
            return None
        if os.path.exists(usage):
            with open(usage, encoding="utf-8") as stats:
                print(f"Copilot usage: {stats.read().strip()}", file=sys.stderr)
        if result.returncode:
            print(f"::warning::{name}: Copilot CLI exited {result.returncode}: "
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
    parser.add_argument("--config", default=str(CONFIG))
    parser.add_argument("--ai", action="store_true", help="ask Copilot when a brief is due")
    parser.add_argument("--due", action="store_true", help="print whether a brief is due")
    parser.add_argument("--model", default=os.environ.get("MARKETS_MODEL") or DEFAULT_MODEL)
    args = parser.parse_args()
    state_path = args.state or os.path.join(os.path.dirname(args.output) or ".",
                                            "markets-state.json")
    try:
        config = load_config(args.config)
        state = load_state(state_path)
        now = int(time.time())
        if args.due:
            print("true" if brief_due(state, datetime.fromtimestamp(now, TZ),
                                      config["schedule"]) else "false")
            return
        sources = collect(datetime.fromtimestamp(now, TZ), config)
        ai = (lambda text: ask_copilot(text, args.model)) if args.ai else None
        digest, new_state = run(now, state, sources, config, ai,
                                PROMPT.read_text(encoding="utf-8"))
        write_atomically(args.output, digest)
        write_atomically(state_path, json.dumps(new_state, separators=(",", ":")) + "\n")
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"Markets digest: {error}\n")
    print(digest, end="")


if __name__ == "__main__":
    main()
