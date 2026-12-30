"""Build tech.json, the X3 Tech & AI brief: a lead story with why it matters,
two more stories of any topic, each marked with whom it matters to (dev,
money or world), and a one-line takeaway, for a reader who is both a
software engineer and an investor.

Twice a day, at the start of each brief window in tech_config.json (Israel
time), Python fetches the latest headlines from keyless feeds (Techmeme,
Hacker News, GitHub Changelog, The Verge AI, BBC World and Business, Globes),
flags the ones that mention a name on the config's watch list, and GitHub
Copilot CLI picks and writes the stories from those headlines only.
validate() rejects any number not found in the headlines, advice words,
unknown icons, signals or lenses and text the device can't draw;
auto_brief() then lays out the headlines as published (marked
AUTO on the device), watch-list matches first. Between windows the brief is
republished unchanged with a new "generated" time, without fetching. Device
parsing is fixed-size (src/tech.h).

Next to the digest it writes t/index.html (PAGE), the brief's stories as
links to their articles: the device shows a QR code of that page's fixed short
address, which stays small enough for a phone to read.

Usage: python tools/tech_digest.py --output site/tech.json
       [--state site/tech-state.json] [--config tools/tech_config.json]
       [--ai] [--due]
--ai calls `copilot` (Copilot CLI) when a brief is due; --due only prints
whether one is. Standard library only. A failed build leaves the previous
output untouched.
"""
import argparse
import html
import json
import os
import re
import sys
import time
import unicodedata
import xml.etree.ElementTree as ET
from datetime import datetime, timedelta, timezone
from email.utils import parsedate_to_datetime
from pathlib import Path

from markets_digest import (DAYS, DEFAULT_MODEL, NUMBER, TYPOGRAPHY, TZ, ask_copilot,
                            bounded, drawable, fetch)
from trends_digest import write_atomically

FEEDS = {
    "techmeme": "https://www.techmeme.com/feed.xml",
    "github": "https://github.blog/changelog/feed/",
    "verge": "https://www.theverge.com/rss/ai-artificial-intelligence/index.xml",
    "bbc_world": "https://feeds.bbci.co.uk/news/world/rss.xml",
    "bbc_business": "https://feeds.bbci.co.uk/news/business/rss.xml",
    "globes": "https://www.globes.co.il/WebService/Rss/RssFeeder.asmx/FeederNode?iID=1725",
}
HN_TOP = "https://hacker-news.firebaseio.com/v0/topstories.json"
HN_ITEM = "https://hacker-news.firebaseio.com/v0/item/{id}.json"
HN_PAGE = "https://news.ycombinator.com/item?id={id}"
SOURCES = ("techmeme", "hn", "github", "verge", "bbc_world", "bbc_business", "globes")
PER_SOURCE = {"techmeme": 15, "hn": 12, "github": 8, "verge": 8, "bbc_world": 10,
              "bbc_business": 6, "globes": 8}
# Hours; the GitHub Changelog posts a few times a week.
MAX_AGE_H = {"techmeme": 36, "hn": 36, "github": 168, "verge": 48, "bbc_world": 24,
             "bbc_business": 24, "globes": 36}

# Index = the id on the device (src/tech.h); 0 is none.
ICONS = ("", "ai", "chip", "cloud", "code", "deal", "security", "power", "policy", "israel",
         "world")
SIGNALS = ("", "up", "down", "flat", "alert")
LENSES = ("", "dev", "money", "world")  # Whom a story matters to.
MOODS = ("", "COLD", "COOL", "MIXED", "WARM", "HOT")
HERE = Path(__file__).resolve().parent
PROMPT = HERE / "tech_prompt.txt"
CONFIG = HERE / "tech_config.json"

# Byte limits: the C++ buffer sizes in src/tech.h minus one.
LEAD_TITLE_BYTES, LEAD_TEXT_BYTES, TITLE_BYTES, TEXT_BYTES = 71, 127, 31, 71
TAKE_BYTES, WHEN_BYTES, COVER_BYTES = 71, 15, 15
MOOD_HISTORY = 7  # Briefs in the mood trend, the current one last.
HN_NOTABLE = 100  # Points for an "HN ... pts" coverage pill.
STORIES = 2  # Besides the lead.
MAX_DIGEST_BYTES = 2048
PAGE = "t/index.html"  # Next to the digest; the device's QR code points here.
STATE_VERSION = 2
ADVICE = re.compile(r"\b(buy|buying|sell|selling|recommend\w*|advice|advis\w*)\b", re.I)
OUTLET = re.compile(r"\s*\([^()]*\)\s*$")
# AUTO icons: the first rule matching a whole word (any case) wins; else the
# source's default.
ICON_RULES = (
    ("israel", r"Israel|Israeli|Tel Aviv"),
    ("security", r"secur\w*|secrets?|vulnerab\w*|exploit\w*|breach\w*|hack\w*|CVE|malware|ransomware|"
                 r"bug|root"),
    ("policy", r"law\w*|court|regulat\w*|EU|SEC|FTC|DOJ|ban\w*|settle\w*|antitrust|tariff\w*"),
    ("deal", r"rais\w*|funding|IPO|acqui\w*|merger|revenue|earnings|valuation|invest\w*|"
             r"billion|\$\d"),
    ("power", r"power|energy|GW|nuclear|grid"),
    ("chip", r"chips?|GPUs?|semiconductor\w*|Nvidia|NVIDIA|TSMC|Intel|AMD|Arm|CPUs?"),
    ("code", r"code|coding|developers?|GitHub|Copilot|Python|Rust|open source|APIs?|"
             r"compiler|Linux|programming"),
    ("cloud", r"cloud|AWS|Azure|data cent\w*"),
    ("world", r"war|election\w*|president|minister|government|Ukraine|Russia|China|Iran|Gaza|"
              r"climate|storm|earthquake"),
    ("ai", r"AI|models?|LLMs?|OpenAI|Anthropic|Claude|Gemini|GPT\w*|agents?"),
)
DEFAULT_ICON = {"techmeme": "ai", "hn": "code", "github": "code", "verge": "ai",
                "bbc_world": "world", "bbc_business": "deal", "globes": "israel"}


# --- Configuration --------------------------------------------------------------

def load_config(path=CONFIG):
    with open(path, encoding="utf-8") as source:
        config = json.load(source)
    names = []
    for window in config.get("schedule", []):
        if (not window.get("edition") or len(window["edition"].encode()) > WHEN_BYTES
                or not window.get("days") or any(day not in DAYS for day in window["days"])
                or not 0 <= window.get("from", -1) < window.get("to", -1) <= 24):
            raise ValueError(f"tech config: bad schedule window {window}")
        names.append(window["edition"])
    watch = config.get("watch", {})
    if not isinstance(watch, dict) or any(
            not isinstance(terms, list) or not all(isinstance(t, str) and t for t in terms)
            for terms in watch.values()):
        raise ValueError("tech config: watch must map names to lists of words")
    feeds = config.get("feeds", list(SOURCES))
    unknown = [feed for feed in feeds if feed not in SOURCES]
    if unknown:
        raise ValueError(f"tech config: unknown feeds {unknown}")
    return {"schedule": config.get("schedule", []), "watch": watch, "feeds": feeds}


# --- Feeds ----------------------------------------------------------------------

def clean(title):
    text = html.unescape(str(title)).translate(TYPOGRAPHY)
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode()
    return " ".join(text.split())


def parse_time(text):
    if not text:
        return None
    try:
        stamp = parsedate_to_datetime(text)
    except (TypeError, ValueError):
        try:
            stamp = datetime.fromisoformat(text.strip().replace("Z", "+00:00"))
        except ValueError:
            return None
    return stamp if stamp.tzinfo else stamp.replace(tzinfo=timezone.utc)


def feed_items(text):
    """(title, published, link) from an RSS or Atom document."""
    root = ET.fromstring(text)
    items = []
    for node in root.iter():
        tag = node.tag.rsplit("}", 1)[-1]
        if tag not in ("item", "entry"):
            continue
        fields, link = {}, ""
        for child in node:
            name = child.tag.rsplit("}", 1)[-1]
            fields[name] = child.text or ""
            if name == "link" and not link:  # RSS text, or Atom href.
                link = (child.text or child.get("href") or "").strip()
        when = fields.get("pubDate") or fields.get("published") or fields.get("updated")
        items.append((fields.get("title", ""), parse_time(when), link))
    return items


def headline(source, title, published, now, points=None, url=""):
    title = clean(title)
    if source == "techmeme":
        title = OUTLET.sub("", title)
    if not title:
        return None
    age = None if published is None else (now - published.timestamp()) / 3600
    if age is not None and age > MAX_AGE_H[source]:
        return None
    item = {"src": source, "title": title}
    if age is not None:
        item["hours_ago"] = max(0, round(age))
    if points is not None:
        item["points"] = points
    if url.startswith(("https://", "http://")):
        item["url"] = url
    return item


def collect(now, config):
    """Recent headlines per source; one failed feed only drops that feed."""
    found = []
    for source in config["feeds"]:
        try:
            if source == "hn":
                rows = []
                for story in json.loads(fetch(HN_TOP))[:PER_SOURCE["hn"] + 3]:
                    data = json.loads(fetch(HN_ITEM.format(id=int(story))))
                    if data and data.get("type") == "story" and data.get("title"):
                        rows.append(headline("hn", data["title"],
                                             datetime.fromtimestamp(data.get("time", now),
                                                                    timezone.utc),
                                             now, data.get("score"),
                                             data.get("url") or HN_PAGE.format(id=data["id"])))
            else:
                rows = [headline(source, title, when, now, url=link)
                        for title, when, link in feed_items(fetch(FEEDS[source]))]
        except Exception as error:  # noqa: BLE001 - one feed must not stop the rest
            print(f"::warning::tech: {source} feed failed: {error}", file=sys.stderr)
            continue
        found += [row for row in rows if row][:PER_SOURCE[source]]
    if not found:
        raise ValueError("no headlines from any feed")
    return found


def watch_hits(title, watch):
    return [name for name, terms in watch.items()
            if any(re.search(rf"(?<!\w){re.escape(term)}(?!\w)", title) for term in terms)]


def make_facts(headlines, local, edition, config):
    rows = []
    for n, item in enumerate(headlines):
        row = {"id": n, **item}
        hits = watch_hits(item["title"], config["watch"])
        if hits:
            row["watch"] = hits
        rows.append(row)
    return {"edition": edition, "local_time": f"{local:%a %b %d %H:%M} Israel",
            "watch_list": list(config["watch"]), "headlines": rows}


# --- Brief windows (pure) -----------------------------------------------------

def edition_at(local, schedule):
    for window in schedule:
        if DAYS[local.weekday()] in window["days"] and window["from"] <= local.hour < window["to"]:
            return window["edition"]
    return None


def window_key(local, schedule):
    edition = edition_at(local, schedule)
    return None if edition is None else f"{local:%Y-%m-%d}-{edition}"


def next_brief(local, schedule):
    current = window_key(local, schedule)
    at = local.replace(minute=0, second=0, microsecond=0)
    for _ in range(24 * 8):
        at += timedelta(hours=1)
        if window_key(at, schedule) not in (None, current):
            at = at.replace(minute=52)
            return f"{at:%H:%M}" if at.date() == local.date() else f"{at:%a %H:%M}"
    return ""


def latest_edition(local, schedule):
    at = local
    for _ in range(24 * 8):
        if edition_at(at, schedule):
            return edition_at(at, schedule)
        at -= timedelta(hours=1)
    return "Latest"


def brief_due(state, local, schedule):
    key = window_key(local, schedule)
    brief = state.get("brief")
    return key is not None and (not brief or brief.get("key") != key)


# --- Brief text (pure) --------------------------------------------------------

def coverage(rows):
    """The pill text for the headlines behind an item: Hacker News points when
    engineers care, else how many headlines report it. The number comes first:
    the device draws it apart from the rest under the lead's tab. Python counts; the AI
    only says which headlines it used."""
    points = max((row.get("points", 0) for row in rows if row["src"] == "hn"), default=0)
    if points >= HN_NOTABLE:
        return f"{points} HN pts"
    return f"{len(rows)} reports" if len(rows) >= 2 else ""


def sources(data, headlines):
    ids = data.get("ids", [])
    if not isinstance(ids, list) or not all(
            isinstance(n, int) and not isinstance(n, bool) and 0 <= n < len(headlines)
            for n in ids):
        raise ValueError(f"bad headline ids in {data!r}")
    return [headlines[n] for n in sorted(set(ids))]


def public(facts):
    """The facts without links: Copilot doesn't need them, and digits in them
    would pass the number check."""
    return {**facts, "headlines": [{key: value for key, value in row.items() if key != "url"}
                                   for row in facts["headlines"]]}


def link(rows):
    """The article behind an item: its first headline that has a link."""
    return next((row["url"] for row in rows if row.get("url")), "")


def story(data, title_bytes, text_bytes, signal=True):
    if not isinstance(data, dict):
        raise ValueError(f"bad story {data!r}")
    lens = str(data.get("lens", "")).strip().lower()
    if lens not in LENSES[1:]:
        raise ValueError(f"bad lens in {data!r}")
    icon = str(data.get("icon", "")).strip().lower()
    sig = str(data.get("sig", "")).strip().lower() if signal else ""
    title, text = drawable(data.get("title", "")), drawable(data.get("text", ""))
    if icon not in ICONS[1:] or (signal and sig not in SIGNALS[1:]):
        raise ValueError(f"bad icon or signal in {data!r}")
    if not title or not text or len(title) > title_bytes or len(text) > text_bytes:
        raise ValueError(f"story text missing or too long: {data!r}")
    return {"icon": icon, "sig": sig, "lens": lens, "title": title, "text": text}


def validate(reply, facts):
    """The AI's JSON reply as {mood, lead, stories, take}, or ValueError."""
    if not reply or "{" not in reply:
        raise ValueError("no JSON in the reply")
    data = json.loads(reply[reply.index("{"):reply.rindex("}") + 1])
    mood = drawable(data.get("mood", "")).upper()
    if mood not in MOODS[1:]:
        raise ValueError(f"unknown mood {mood!r}")
    lead = story(data.get("lead"), LEAD_TITLE_BYTES, LEAD_TEXT_BYTES, signal=False)
    rows = sources(data["lead"], facts["headlines"])
    lead.update(cover=coverage(rows), url=link(rows))
    raw = data.get("stories")
    if not isinstance(raw, list) or len(raw) != STORIES:
        raise ValueError(f"need exactly {STORIES} stories")
    stories = []
    for item in raw:
        rows = sources(item, facts["headlines"])
        stories.append({**story(item, TITLE_BYTES, TEXT_BYTES), "cover": coverage(rows),
                        "url": link(rows)})
    take = drawable(data.get("take", ""))
    if not take or len(take) > TAKE_BYTES:
        raise ValueError("takeaway missing or too long")
    allowed = {n.replace(",", "") for n in NUMBER.findall(json.dumps(public(facts)))}
    texts = [lead["title"], lead["text"], take] + [
        part for item in stories for part in (item["title"], item["text"])]
    for text in texts:
        unknown = [n for n in NUMBER.findall(text) if n.replace(",", "") not in allowed]
        if unknown:
            raise ValueError(f"numbers not in the headlines: {unknown} in {text!r}")
        if ADVICE.search(text):
            raise ValueError(f"advice wording: {text!r}")
    return {"mood": mood, "lead": lead, "take": take, "stories": stories}


def guess_icon(item):
    for icon, pattern in ICON_RULES:
        if re.search(rf"(?<!\w)(?:{pattern})(?!\w)", item["title"], re.I):
            return icon
    return DEFAULT_ICON[item["src"]]


def guess_lens(item, icon):
    """The source decides when it has a clear reader; else the icon."""
    source = item["src"]
    if source in ("hn", "github"):
        return "dev"
    if source == "bbc_world":
        return "world"
    if source in ("bbc_business", "globes") or icon in ("deal", "chip", "power", "cloud"):
        return "money"
    return "dev" if icon in ("code", "security", "ai") else "world"


def auto_brief(headlines, config):
    """Headlines as published, watch-list matches first, when the AI's text isn't used:
    the top tech news as the lead, then the top developer item and the top world
    or business item."""
    def ranked(source, key=None):
        rows = [item for item in headlines if item["src"] == source]
        if key:
            rows.sort(key=key)
        return sorted(rows, key=lambda item: not watch_hits(item["title"], config["watch"]))

    def plain(item, limit):
        icon = guess_icon(item)
        return {"icon": icon, "sig": "", "lens": guess_lens(item, icon), "title": "",
                "text": bounded(item["title"], limit), "cover": coverage([item]),
                "url": item.get("url", ""), "full": item["title"]}

    news = ranked("techmeme") + ranked("verge")
    dev = ranked("github")[:1] + ranked("hn", key=lambda item: -item.get("points", 0))
    world = ranked("bbc_world") + ranked("globes") + ranked("bbc_business")
    lead = (news or dev or world)[0]
    picks = []
    for pool in (dev + news + world, world + news + dev):
        pick = next((item for item in pool if item is not lead and item not in picks), None)
        if pick:
            picks.append(pick)
    return {"mood": "", "take": "", "lead": plain(lead, LEAD_TEXT_BYTES),
            "stories": [plain(item, TEXT_BYTES) for item in picks]}


def prompt(facts, template):
    return (template.replace("{edition}", facts["edition"])
            .replace("{icons}", ", ".join(ICONS[1:]))
            .replace("{signals}", ", ".join(SIGNALS[1:]))
            .replace("{lenses}", ", ".join(LENSES[1:]))
            .replace("{moods}", ", ".join(MOODS[1:]))
            .replace("{facts}", json.dumps(public(facts), indent=1)))


# --- Digest (pure) ------------------------------------------------------------

def build(brief, local, generated, config, moods=()):
    lead = brief["lead"]
    result = {"v": 1, "generated": generated, "ai": brief["ai"],
              "mood": MOODS.index(brief.get("mood", "")),
              "ed": bounded(brief["edition"], WHEN_BYTES),
              "when": bounded(brief["when"], WHEN_BYTES),
              "next": bounded(next_brief(local, config["schedule"]), WHEN_BYTES),
              "lead_t": bounded(lead["title"], LEAD_TITLE_BYTES),
              "lead": bounded(lead["text"], LEAD_TEXT_BYTES),
              "lead_i": ICONS.index(lead["icon"]),
              "lead_l": LENSES.index(lead["lens"]),
              "lead_c": bounded(lead.get("cover", ""), COVER_BYTES)}
    for n, item in enumerate(brief["stories"][:STORIES]):
        result.update({f"s{n}_t": bounded(item["title"], TITLE_BYTES),
                       f"s{n}": bounded(item["text"], TEXT_BYTES),
                       f"s{n}_i": ICONS.index(item["icon"]),
                       f"s{n}_s": SIGNALS.index(item["sig"]),
                       f"s{n}_l": LENSES.index(item["lens"]),
                       f"s{n}_c": bounded(item.get("cover", ""), COVER_BYTES)})
    result["take"] = bounded(brief.get("take", ""), TAKE_BYTES)
    result["qr"] = 1  # t/index.html is published with this digest.
    if brief["ai"] and moods:
        result["mh"] = "".join(str(level) for level in moods[-MOOD_HISTORY:])
    encoded = json.dumps(result, separators=(",", ":")) + "\n"
    if len(encoded.encode("utf-8")) > MAX_DIGEST_BYTES:
        raise ValueError("Tech digest exceeds size limit")
    return encoded


def run(now, state, headlines, config, ai=None, template=""):
    """The digest text and the new state. `headlines` is called (no arguments)
    only when a new brief is needed; `ai` maps a prompt to the model's reply
    (or None) and is called only when a brief window starts."""
    local = datetime.fromtimestamp(now, TZ)
    schedule = config["schedule"]
    brief = state.get("brief")
    moods = [level for level in state.get("moods", []) if isinstance(level, int)]
    due = brief_due(state, local, schedule)
    if due or not brief:
        rows = headlines()
        edition = latest_edition(local, schedule)
        facts = make_facts(rows, local, edition, config)
        text, used_ai = None, 0
        if due and ai:
            try:
                text = validate(ai(prompt(facts, template)), facts)
                used_ai = 1
            except (ValueError, TypeError, AttributeError, json.JSONDecodeError) as error:
                print(f"::warning::tech: AI brief rejected ({error}); using AUTO",
                      file=sys.stderr)
        brief = {"key": window_key(local, schedule) or "", "edition": edition, "at": now,
                 "when": f"{local:%a %H:%M}", "ai": used_ai, **(text or auto_brief(rows, config))}
        if used_ai:
            moods = (moods + [MOODS.index(brief["mood"])])[-MOOD_HISTORY:]
    digest = build(brief, local, now, config, moods)
    return digest, {"v": STATE_VERSION, "brief": brief, "moods": moods}


def page(brief):
    """t/index.html: the brief's items as links to their articles."""
    def item(entry, tag):
        title = html.escape(entry.get("title") or entry.get("full") or entry.get("text", ""))
        text = html.escape(entry["text"]) if entry.get("title") else ""
        url = entry.get("url", "")
        if url.startswith(("https://", "http://")):
            title = f'<a href="{html.escape(url)}">{title}</a>'
        return f"<{tag}>{title}</{tag}>" + (f"<p>{text}</p>" if text else "")

    heading = html.escape(f"{brief['edition']} brief, {brief['when']}"
                          + (" (AI)" if brief["ai"] else " (headlines as published)"))
    body = "".join([item(brief["lead"], "h2")] + [item(entry, "h3")
                                                     for entry in brief["stories"]])
    take = f"<p><b>{html.escape(brief['take'])}</b></p>" if brief.get("take") else ""
    return ("<!doctype html><html lang=en><meta charset=utf-8>"
            '<meta name=viewport content="width=device-width,initial-scale=1">'
            "<title>Tech &amp; AI brief</title>"
            "<style>body{font:18px/1.4 system-ui,sans-serif;margin:1em auto;max-width:40em;"
            "padding:0 1em}a{color:#0645ad}</style>"
            f"<h1>Tech &amp; AI</h1><p>{heading}</p>{body}{take}</html>\n")


# --- I/O ----------------------------------------------------------------------

def load_state(path):
    try:
        with open(path, encoding="utf-8") as source:
            state = json.load(source)
        return state if isinstance(state, dict) and state.get("v") == STATE_VERSION else {}
    except (OSError, ValueError):
        return {}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="site/tech.json")
    parser.add_argument("--state")
    parser.add_argument("--config", default=str(CONFIG))
    parser.add_argument("--ai", action="store_true", help="ask Copilot when a brief is due")
    parser.add_argument("--due", action="store_true", help="print whether a brief is due")
    parser.add_argument("--model", default=os.environ.get("TECH_MODEL") or DEFAULT_MODEL)
    args = parser.parse_args()
    state_path = args.state or os.path.join(os.path.dirname(args.output) or ".",
                                            "tech-state.json")
    try:
        config = load_config(args.config)
        state = load_state(state_path)
        now = int(time.time())
        if args.due:
            print("true" if brief_due(state, datetime.fromtimestamp(now, TZ),
                                      config["schedule"]) else "false")
            return
        ai = (lambda text: ask_copilot(text, args.model, "tech")) if args.ai else None
        digest, new_state = run(now, state, lambda: collect(now, config), config, ai,
                                PROMPT.read_text(encoding="utf-8"))
        write_atomically(args.output, digest)
        write_atomically(state_path, json.dumps(new_state, separators=(",", ":")) + "\n")
        page_path = os.path.join(os.path.dirname(args.output) or ".", PAGE)
        os.makedirs(os.path.dirname(page_path), exist_ok=True)
        write_atomically(page_path, page(new_state["brief"]))
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"Tech digest: {error}\n")
    print(digest, end="")


if __name__ == "__main__":
    main()
