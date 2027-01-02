"""Publish a bounded WSL calendar from curated facts. No network requests."""

import argparse
from datetime import date, datetime, time, timedelta
import json
import os
from pathlib import Path
import sys
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from wake_schedule import fields, integer

CALENDAR = Path(__file__).with_name("wsl_calendar.json")
EPOCH = date(1970, 1, 1)
MAX_STOPS = 14
MAX_DIGEST_BYTES = 2048
BREAK_TYPES = {"reef": 1, "point": 2, "beach": 3, "pool": 4}


def label(value, name, limit):
    if (not isinstance(value, str) or not value or len(value) > limit
            or value != value.strip() or not value.isascii() or not value.isprintable()):
        raise ValueError(f"{name} must be 1 to {limit} printable ASCII characters")
    return value


def event_date(value, name, year):
    if not isinstance(value, str):
        raise ValueError(f"{name} must be a {year} date in YYYY-MM-DD format")
    day = date.fromisoformat(value)
    if day.year != year or day.isoformat() != value:
        raise ValueError(f"{name} must be a {year} date in YYYY-MM-DD format")
    return day


def midnight(day, zone):
    return datetime.combine(day, time.min, zone)


def build(calendar, generated):
    fields(calendar, "calendar", ("year", "stops"), ("counted_results", "finale_points", "alerts"))
    year = integer(calendar["year"], "year", 2020, 2099)
    stops = calendar["stops"]
    if not isinstance(stops, list) or not 1 <= len(stops) <= MAX_STOPS:
        raise ValueError(f"stops must contain 1 to {MAX_STOPS} events")
    digest = {"v": 1, "generated": integer(generated, "generated", 1, 0xFFFFFFFF),
              "year": year, "count": len(stops)}
    if "counted_results" in calendar:
        digest["counted"] = integer(calendar["counted_results"], "counted_results", 1, len(stops))
    if "finale_points" in calendar:
        digest["finale"] = integer(calendar["finale_points"], "finale_points", 1, 65535)
    previous_end = 0
    countries = set()
    for i, stop in enumerate(stops, 1):
        key = f"s{i}"
        fields(stop, key, ("name", "place", "zone", "start", "end"),
               ("break", "wave", "note", "country"))
        name = label(stop["name"], f"{key}.name", 18)
        place = label(stop["place"], f"{key}.place", 12)
        zone = ZoneInfo(label(stop["zone"], f"{key}.zone", 64))
        start = event_date(stop["start"], f"{key}.start", year)
        end = event_date(stop["end"], f"{key}.end", year)
        close_day = end + timedelta(days=1)
        opening = midnight(start, zone)
        opens = int(opening.timestamp())
        closes = int(midnight(close_day, zone).timestamp())
        if end < start or opens < previous_end:
            raise ValueError(f"{key}: windows must be ordered and cannot overlap")
        previous_end = closes
        countries.add(label(stop.get("country", place), f"{key}.country", 20))
        wave = label(stop["wave"], f"{key}.wave", 20) if "wave" in stop else None
        note = label(stop["note"], f"{key}.note", 55) if "note" in stop else None
        if "g" not in digest and closes > generated:
            digest["g"] = i
            if wave:
                digest["gw"] = wave
            if note:
                digest["gn"] = note
        digest.update({key: name, key + "p": place, key + "d": (start - EPOCH).days,
                       key + "e": (end - EPOCH).days, key + "a": opens, key + "b": closes})
        if "break" in stop:
            kind = stop["break"]
            if not isinstance(kind, str) or kind not in BREAK_TYPES:
                raise ValueError(f"{key}.break must be reef, point, beach or pool")
            digest[key + "k"] = BREAK_TYPES[kind]
        offset = opening.utcoffset()
        for delta in range(1, (close_day - start).days + 1):
            day = start + timedelta(days=delta)
            next_offset = midnight(day, zone).utcoffset()
            if next_offset != offset:
                if key + "t" in digest:
                    raise ValueError(f"{key}: window crosses more than one midnight offset change")
                digest[key + "t"] = (day - EPOCH).days
                offset = next_offset
    digest["countries"] = len(countries)
    digest.update(active_alert(calendar.get("alerts", []), generated))
    return digest


def active_alert(alerts, generated):
    """The first verified alert still in force, as ax/at/al keys."""
    if not isinstance(alerts, list):
        raise ValueError("alerts must be a list")
    chosen = {}
    for i, alert in enumerate(alerts, 1):
        name = f"alerts[{i}]"
        fields(alert, name, ("title", "text", "expires", "source"), ())
        title = label(alert["title"], f"{name}.title", 20)
        text = label(alert["text"], f"{name}.text", 55)
        source = alert["source"]
        if not isinstance(source, str) or not source.startswith("https://") or len(source) < 12:
            raise ValueError(f"{name}.source must be an https:// link to the announcement")
        try:
            expires = datetime.fromisoformat(alert["expires"])
        except (TypeError, ValueError):
            raise ValueError(f"{name}.expires must be an ISO date and time") from None
        if expires.tzinfo is None:
            raise ValueError(f"{name}.expires must include a UTC offset")
        expiry = int(expires.timestamp())
        if not chosen and generated < expiry <= 0xFFFFFFFF:
            chosen = {"ax": expiry, "at": title, "al": text}
    return chosen


def write_atomically(output, payload):
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(output.suffix + ".tmp")
    temporary.write_text(payload + "\n", encoding="utf-8")
    os.replace(temporary, output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--calendar", type=Path, default=CALENDAR)
    parser.add_argument("--output", type=Path, default=Path("site/wsl.json"))
    args = parser.parse_args()
    try:
        calendar = json.loads(args.calendar.read_text(encoding="utf-8"))
        payload = json.dumps(build(calendar, int(datetime.now().timestamp())), separators=(",", ":"))
        if len(payload) + 1 > MAX_DIGEST_BYTES:
            raise ValueError(f"digest exceeds {MAX_DIGEST_BYTES} bytes")
        write_atomically(args.output, payload)
    except (ValueError, OSError, ZoneInfoNotFoundError) as error:
        sys.exit(f"WSL calendar not published: {error}")
    print(payload)


if __name__ == "__main__":
    main()
