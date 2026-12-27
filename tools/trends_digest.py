"""Build trends.json for the X3 dashboard from Google Trends and Bluesky.

The digest contains the three highest-traffic drawable English/Hebrew searches
from each Google Trends RSS region, each with its start time and a guessed kind
(sport, screen, weather, transit or none), plus the top search's lead news
headline. It also keeps one Bluesky trend in an allowed category whose status is
exactly "trending" (collected, but not drawn for now). Device parsing is
fixed-size (src/trends.h).

Usage: python tools/trends_digest.py --output site/trends.json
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
MAX_DIGEST_BYTES = 2048
SEARCHES = 3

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
    """Guess an icon kind from the title, news headlines and news sources."""
    text = " " + " ".join([title] + [part for item in news for part in item]).lower() + " "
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
        byte_limit = 63 if any(ord(char) > 0x7F for char in title) else 79
        title = bounded(title, byte_limit)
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
            "news": bounded(lead[0], 159),
            "source": bounded(lead[1], 39),
        })
    # Stable sort keeps feed order for equal traffic.
    candidates.sort(key=lambda entry: -entry["traffic"])
    empty = {"title": "", "traffic": 0, "started": 0, "kind": "", "news": "", "source": ""}
    return (candidates + [empty] * count)[:count]


def region(prefix, searches):
    """Flat device keys: prefix, prefix2, prefix3 and the top search's news."""
    fields = {}
    for index, search in enumerate(searches):
        key = prefix if index == 0 else f"{prefix}{index + 1}"
        fields[key] = search["title"]
        fields[f"{key}_traffic"] = search["traffic"]
        fields[f"{key}_started"] = search["started"]
        fields[f"{key}_kind"] = search["kind"]
    fields[f"{prefix}_news"] = searches[0]["news"]
    fields[f"{prefix}_source"] = searches[0]["source"]
    return fields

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


def build(us_xml, il_xml, bluesky_json, generated=None):
    return {
        "v": 1,
        "generated": (generated if generated is not None else
                      int(datetime.now(timezone.utc).timestamp())),
        **region("us", google_searches(us_xml)),
        **region("il", google_searches(il_xml)),
        **bluesky_topic(bluesky_json),
    }

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="site/trends.json")
    args = parser.parse_args()
    digest = build(fetch(GOOGLE_US), fetch(GOOGLE_IL),
                   json.loads(fetch(BLUESKY).decode("utf-8")))
    text = json.dumps(digest, ensure_ascii=False, separators=(",", ":"))
    if len(text.encode("utf-8")) > MAX_DIGEST_BYTES:
        sys.exit(f"digest too large: {len(text.encode('utf-8'))} bytes")
    path = os.path.abspath(args.output)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    temporary = path + ".tmp"
    try:
        with open(temporary, "w", encoding="utf-8") as output:
            output.write(text)
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.remove(temporary)
    print(json.dumps(digest, ensure_ascii=True, indent=1))


if __name__ == "__main__":
    main()
