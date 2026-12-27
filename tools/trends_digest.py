"""Build trends.json for the X3 dashboard from Google Trends and Bluesky.

The digest contains the three highest-traffic drawable English/Hebrew searches
from each Google Trends RSS region, each with its start time and a guessed kind
(sport, screen, weather, transit or none), plus the top search's lead news
headline. It also keeps one Bluesky trend in an allowed category whose status is
exactly "trending" (collected, but not drawn for now). Device parsing is
fixed-size (src/trends.h).

History comes from the previous run's trends-state.json: each search gets a
mark (new today, up or down since the last run), searches trending in both
countries are flagged, and each region has the time its #1 took the top spot,
up to three earlier #1s and a tally of the kinds seen in its top three over
the last 24 hours.

Usage: python tools/trends_digest.py --output site/trends.json
       [--state site/trends-state.json]
Standard library only. A failed fetch leaves the previous output untouched.
"""
import argparse
import json
import os
import re
import sys
import time
import urllib.request
import xml.etree.ElementTree as ET
from datetime import datetime, timezone
from email.utils import parsedate_to_datetime

GOOGLE_US = "https://trends.google.com/trending/rss?geo=US"
GOOGLE_IL = "https://trends.google.com/trending/rss?geo=IL"
BLUESKY = ("https://public.api.bsky.app/xrpc/app.bsky.unspecced.getTrends"
           "?limit=25")
CATEGORIES = {"science-tech", "culture", "other"}
MAX_DIGEST_BYTES = 3072
SEARCHES = 3
STATE_VERSION = 1
HISTORY_S = 24 * 3600
# Ranks older than this are not compared, so an outage does not mark everything.
FRESH_S = 3 * 3600
EARLIER = 3
EARLIER_TITLE_BYTES = 24
MAX_TOPS = 8
KIND_ORDER = ("sport", "screen", "weather", "transit")
# Words too common to link a US and an Israeli search on their own.
COMMON_WORDS = {
    "weather", "tomorrow", "today", "tonight", "game", "games", "news", "live",
    "score", "scores", "results", "schedule", "standings", "update", "time",
    "forecast", "stream", "match", "season", "2025", "2026", "2027",
}

# Kind guesses, checked in this order against the title, news headlines and
# sources (lowercase). A wrong or missing guess only changes the icon.
KINDS = (
    ("weather", ("weather", "forecast", "storm", "snow", "rain", "hurricane",
                 "tornado", "heat wave", "מזג אוויר", "מזג האוויר", "גשם", "שלג",
                 "סערה", "תחזית")),
    ("transit", ("train", "railway", " rail", "bus ", "flight", "airport",
                 "airline", "traffic", "subway", "רכבת", "אוטובוס", "טיסה",
                 "נתב\"ג", "תחבורה", "פקק")),
    ("sport", (" vs ", " vs. ", "נגד", "espn", "nfl", "nba", "nhl", "mlb", "ufc",
               "fifa", "uefa", "premier league", "standings", "playoff",
               "sport", "ספורט", "כדורגל", "כדורסל", "ליגה")),
    ("screen", ("netflix", "movie", "film", "series", "season", "episode",
                "tv ", "hbo", "disney", "album", "concert", "singer", "actor",
                "actress", "people.com", "variety", "hollywood", "deadline",
                "billboard", "סדרה", "סרט", "הופעה", "זמר", "שחקן")),
)


def fetch(url, attempts=3):
    request = urllib.request.Request(url, headers={"User-Agent": "xteink-x3-dashboard/1.0"})
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                return response.read()
        except Exception:
            if attempt + 1 == attempts:
                raise
            time.sleep(attempt + 1)


def drawable(text):
    """True for ASCII and Hebrew text supported by the device fonts."""
    return bool(text) and all(
        0x20 <= ord(char) <= 0x7E or
        0x0591 <= ord(char) <= 0x05C7 or 0x05D0 <= ord(char) <= 0x05EA or
        ord(char) in (0x05BE, 0x05F3, 0x05F4)
        for char in text
    )


def traffic_value(text):
    match = re.search(r"\d[\d,]*", text or "")
    return int(match.group().replace(",", "")) if match else 0


def bounded(text, max_bytes):
    """Keep whole UTF-8 characters within a device field's byte capacity."""
    result = []
    size = 0
    for char in text:
        encoded = char.encode("utf-8")
        if size + len(encoded) > max_bytes:
            break
        result.append(char)
        size += len(encoded)
    return "".join(result)


def kind_of(title, news):
    """Guess an icon kind from the title, else from the news headlines and sources.

    The title is checked first so that, for example, "hawks vs spurs" stays a
    sport even when a related headline mentions the weather.
    """
    texts = (" " + title.lower() + " ",
             " " + " ".join([title] + [part for item in news for part in item]).lower() + " ")
    for text in texts:
        for kind, words in KINDS:
            if any(word in text for word in words):
                return kind
    return ""


def started_at(text):
    try:
        return int(parsedate_to_datetime(text).timestamp())
    except (TypeError, ValueError):
        return 0


def google_searches(xml, count=SEARCHES):
    """Highest-traffic supported searches as dicts, padded with empty entries.

    Each has title, traffic, started (Unix seconds, 0 if unknown), kind and the
    first drawable related news headline and source (empty if none).
    """
    root = ET.fromstring(xml)
    candidates = []
    for item in root.findall(".//item"):
        title = item.findtext("title", "").strip()
        if not drawable(title):
            continue
        # Device limits (src/trends.h): 63-byte titles, 111-byte headlines, 31-byte sources.
        title = bounded(title, 63)
        if any(title == existing["title"] for existing in candidates):
            continue
        news = [((entry.findtext("{*}news_item_title") or "").strip(),
                 (entry.findtext("{*}news_item_source") or "").strip())
                for entry in item.findall("{*}news_item")]
        lead = next(((headline, source) for headline, source in news
                     if drawable(headline) and drawable(source)), ("", ""))
        candidates.append({
            "title": title,
            "traffic": traffic_value(item.findtext("{*}approx_traffic", "")),
            "started": started_at(item.findtext("pubDate")),
            "kind": kind_of(title, news),
            "news": bounded(lead[0], 111),
            "source": bounded(lead[1], 31),
        })
    # Stable sort keeps feed order for equal traffic.
    candidates.sort(key=lambda entry: -entry["traffic"])
    empty = {"title": "", "traffic": 0, "started": 0, "kind": "", "news": "", "source": ""}
    return (candidates + [empty] * count)[:count]


def region(prefix, searches, history, others):
    """Flat device keys: prefix, prefix2, prefix3, the top search's news and history."""
    fields = {}
    for index, search in enumerate(searches):
        key = prefix if index == 0 else f"{prefix}{index + 1}"
        fields[key] = search["title"]
        fields[f"{key}_traffic"] = search["traffic"]
        fields[f"{key}_started"] = search["started"]
        fields[f"{key}_kind"] = search["kind"]
        fields[f"{key}_mark"] = history["marks"][index]
        fields[f"{key}_both"] = int(any(related(search["title"], other["title"])
                                        for other in others))
    fields[f"{prefix}_news"] = searches[0]["news"]
    fields[f"{prefix}_source"] = searches[0]["source"]
    fields[f"{prefix}_top_since"] = history["top_since"]
    fields[f"{prefix}_earlier"] = history["earlier"]
    fields[f"{prefix}_mix"] = history["mix"]
    return fields

def words(title):
    return {word for word in re.findall(r"[a-z0-9\u05d0-\u05ea]+", title.lower())
            if len(word) >= 4 and word not in COMMON_WORDS}


def related(first, second):
    """True when two searches name the same thing (same title or a shared word)."""
    if not first or not second:
        return False
    return first.lower() == second.lower() or bool(words(first) & words(second))


def advance(searches, old, now, fresh):
    """History fields for one region and its next state.

    `old` is the region's previous state ({"ranks", "tops", "seen"}), or None.
    Ranks are compared only when `fresh`.
    """
    old = old if isinstance(old, dict) else {}
    ranks = old.get("ranks") if fresh and isinstance(old.get("ranks"), list) else None
    seen = {title: value for title, value in (old.get("seen") or {}).items()
            if isinstance(value, list) and len(value) == 2 and isinstance(value[1], int)
            and value[1] >= now - HISTORY_S}
    marks = []
    for index, search in enumerate(searches):
        title = search["title"]
        mark = ""
        if title and ranks is not None:
            if title in ranks:
                previous = ranks.index(title)
                mark = "up" if index < previous else "down" if index > previous else ""
            elif title not in seen:
                mark = "new"
        marks.append(mark)
    for search in searches:
        if search["title"]:
            seen[search["title"]] = [search["kind"], now]

    tops = [entry for entry in (old.get("tops") or [])
            if isinstance(entry, list) and len(entry) == 2 and isinstance(entry[0], int)
            and isinstance(entry[1], str)]
    top = searches[0]["title"]
    if top and not (tops and tops[-1][1] == top):
        tops.append([now, top])
    current = tops[-1] if top and tops else None
    tops = [entry for entry in tops if entry[0] >= now - HISTORY_S or entry is current]
    tops = tops[-MAX_TOPS:]
    earlier = [entry for entry in tops if entry is not current][-EARLIER:]
    earlier_text = "|".join(
        f"{since} {bounded(title.replace('|', '/'), EARLIER_TITLE_BYTES)}"
        for since, title in earlier)
    mix = ",".join(str(sum(1 for kind, _ in seen.values() if kind == name))
                   for name in KIND_ORDER)
    fields = {
        "marks": marks,
        "top_since": current[0] if current else 0,
        "earlier": earlier_text,
        "mix": mix,
    }
    state = {"ranks": [search["title"] for search in searches if search["title"]],
             "tops": tops, "seen": seen}
    return fields, state


def bluesky_topic(payload):
    result = payload.get("trends", [])
    for trend in result:
        title = trend.get("displayName") or trend.get("topic") or ""
        description = trend.get("description") or ""
        category = trend.get("category") or ""
        if (trend.get("status") == "trending" and category in CATEGORIES and
                drawable(title) and drawable(description)):
            title_limit = 63 if any(ord(char) > 0x7F for char in title) else 79
            description_limit = 63 if any(ord(char) > 0x7F for char in description) else 199
            return {
                "topic": bounded(title, title_limit),
                "description": bounded(description, description_limit),
                "category": category,
            }
    return {"topic": "", "description": "", "category": ""}


def build(us_xml, il_xml, bluesky_json, generated=None, state=None):
    """Returns the digest and the state for the next run."""
    now = (generated if generated is not None else
           int(datetime.now(timezone.utc).timestamp()))
    if not (isinstance(state, dict) and state.get("v") == STATE_VERSION):
        state = {}
    previous = state.get("generated")
    fresh = isinstance(previous, int) and 0 <= now - previous <= FRESH_S
    us, il = google_searches(us_xml), google_searches(il_xml)
    us_history, us_state = advance(us, state.get("us"), now, fresh)
    il_history, il_state = advance(il, state.get("il"), now, fresh)
    digest = {
        "v": 1,
        "generated": now,
        **region("us", us, us_history, il),
        **region("il", il, il_history, us),
        **bluesky_topic(bluesky_json),
    }
    return digest, {"v": STATE_VERSION, "generated": now, "us": us_state, "il": il_state}


def load_state(path):
    try:
        with open(path, encoding="utf-8") as source:
            return json.load(source)
    except (OSError, ValueError):
        return None


def write_atomically(path, text):
    path = os.path.abspath(path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    temporary = path + ".tmp"
    try:
        with open(temporary, "w", encoding="utf-8") as output:
            output.write(text)
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.remove(temporary)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="site/trends.json")
    parser.add_argument("--state", help="history file (default: trends-state.json "
                                        "next to the output)")
    args = parser.parse_args()
    state_path = args.state or os.path.join(os.path.dirname(os.path.abspath(args.output)),
                                             "trends-state.json")
    digest, state = build(fetch(GOOGLE_US), fetch(GOOGLE_IL),
                          json.loads(fetch(BLUESKY).decode("utf-8")),
                          state=load_state(state_path))
    text = json.dumps(digest, ensure_ascii=False, separators=(",", ":"))
    if len(text.encode("utf-8")) > MAX_DIGEST_BYTES:
        sys.exit(f"digest too large: {len(text.encode('utf-8'))} bytes")
    write_atomically(args.output, text)
    write_atomically(state_path, json.dumps(state, ensure_ascii=False, separators=(",", ":")))
    print(json.dumps(digest, ensure_ascii=True, indent=1))


if __name__ == "__main__":
    main()
