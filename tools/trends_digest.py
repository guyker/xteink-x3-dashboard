"""Build trends.json for the X3 dashboard from Google Trends and Bluesky.

The digest contains the two highest-traffic drawable English/Hebrew searches
from each Google Trends RSS region, plus one Bluesky trend in an allowed category
whose status is exactly "trending" (collected, but not drawn for now). Device
parsing is fixed-size (src/trends.h).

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

GOOGLE_US = "https://trends.google.com/trending/rss?geo=US"
GOOGLE_IL = "https://trends.google.com/trending/rss?geo=IL"
BLUESKY = ("https://public.api.bsky.app/xrpc/app.bsky.unspecced.getTrends"
           "?limit=25")
CATEGORIES = {"science-tech", "culture", "other"}
MAX_DIGEST_BYTES = 2048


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


def google_searches(xml, count=2):
    """Highest-traffic supported titles, padded with (0, "") to count entries."""
    root = ET.fromstring(xml)
    candidates = []
    for item in root.findall(".//item"):
        title = item.findtext("title", "").strip()
        if not drawable(title):
            continue
        byte_limit = 63 if any(ord(char) > 0x7F for char in title) else 79
        title = bounded(title, byte_limit)
        if any(title == existing for _, existing in candidates):
            continue
        traffic = item.findtext("{*}approx_traffic", "")
        candidates.append((traffic_value(traffic), title))
    # Stable sort keeps feed order for equal traffic.
    candidates.sort(key=lambda entry: -entry[0])
    return (candidates + [(0, "")] * count)[:count]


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
    (us_traffic, us_title), (us2_traffic, us2_title) = google_searches(us_xml)
    (il_traffic, il_title), (il2_traffic, il2_title) = google_searches(il_xml)
    topic = bluesky_topic(bluesky_json)
    return {
        "v": 1,
        "generated": (generated if generated is not None else
                      int(datetime.now(timezone.utc).timestamp())),
        "us": us_title,
        "us_traffic": us_traffic,
        "us2": us2_title,
        "us2_traffic": us2_traffic,
        "il": il_title,
        "il_traffic": il_traffic,
        "il2": il2_title,
        "il2_traffic": il2_traffic,
        **topic,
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
