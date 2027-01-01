"""Validate local X3 build inputs and generate headers in the build directory."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import re
from urllib.parse import quote, urlsplit
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

import wake_schedule


ROOT = Path(__file__).resolve().parents[1]
FEEDS = ("sport", "surf", "trends", "prediction", "markets", "tech", "wsl")
DEFAULT_LOCATION = {
    "label": "KFAR SABA", "latitude": 32.175, "longitude": 34.907,
    "timezone": "Asia/Jerusalem",
}
FIRST = int(datetime(2020, 1, 1, tzinfo=timezone.utc).timestamp())
END = int(datetime(2051, 1, 1, tzinfo=timezone.utc).timestamp())


def object_fields(value, allowed, name):
    if not isinstance(value, dict) or value.keys() - set(allowed):
        raise ValueError(f"{name} must be an object with supported fields")
    return value


def coordinate(value, limit):
    if type(value) not in (int, float) or not math.isfinite(value) or abs(value) > limit:
        raise ValueError("latitude or longitude is out of range")
    return value


def endpoint(value):
    if not isinstance(value, str) or not re.fullmatch(r"https://[!-~]{1,240}", value):
        raise ValueError("digest URL must be a short HTTPS URL")
    parsed = urlsplit(value)
    if not parsed.hostname or "@" in parsed.netloc or "?" in value or "#" in value or "\\" in value:
        raise ValueError("digest URL must have a host and no user info, query or fragment")
    _ = parsed.port
    return value


def load_profile(path):
    profile = {} if path is None else json.loads(
        path.read_text(encoding="utf-8-sig"), object_pairs_hook=wake_schedule.unique_object
    )
    object_fields(profile, ("location", "feeds", "calendar", "wake_schedule"), "profile")
    location = dict(DEFAULT_LOCATION)
    if "location" in profile:
        supplied = object_fields(profile["location"], location, "location")
        if supplied.keys() != location.keys():
            raise ValueError("location requires label, latitude, longitude and timezone")
        location.update(supplied)
    label = location["label"]
    if not isinstance(label, str) or not re.fullmatch(r"[ -~]{1,24}", label) or not label.strip():
        raise ValueError("location label must be 1–24 printable ASCII characters")
    coordinate(location["latitude"], 90)
    coordinate(location["longitude"], 180)
    name = location["timezone"]
    if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_+/-]+", name):
        raise ValueError("timezone must be an IANA zone such as Europe/London")
    feeds = {key: endpoint(value) for key, value in
             object_fields(profile.get("feeds", {}), FEEDS, "feeds").items()}
    calendar = profile.get("calendar", "existing" if location == DEFAULT_LOCATION else "off")
    if calendar not in ("existing", "off"):
        raise ValueError("calendar must be 'existing' or 'off'")
    if "wake_schedule" in profile:
        plan = wake_schedule.parse(profile["wake_schedule"])
    else:
        plan = wake_schedule.load(ROOT / "wake_schedule.json")
    return location, feeds, calendar, plan


def transitions(zone):
    def offset(at):
        return int(datetime.fromtimestamp(at, timezone.utc).astimezone(zone)
                   .utcoffset().total_seconds() // 60)

    previous = offset(FIRST)
    changes = [(FIRST, previous)]
    for at in range(FIRST + 21600, END + 1, 21600):
        current = offset(at)
        if current == previous:
            continue
        low, high = (at - 21600) // 60, at // 60
        while high - low > 1:
            middle = (low + high) // 2
            if offset(middle * 60) == previous:
                low = middle
            else:
                high = middle
        if high * 60 < END:
            changes.append((high * 60, current))
        previous = current
    return changes


def profile_header(location, feeds, calendar, changes, schedule):
    position = (f'latitude={location["latitude"]}&longitude={location["longitude"]}'
                f'&timezone={quote(location["timezone"], safe="")}')
    # Keep secrets out of the compatibility key. It is not a security boundary.
    inputs = json.dumps([location, feeds, calendar, changes], sort_keys=True) + schedule
    identifier = hashlib.sha256(inputs.encode()).hexdigest()[:8]
    lines = [
        "#pragma once", '#include "profile_clock.h"',
        f'#define X3_WEATHER_POSITION {json.dumps(position)}',
        *[line for key, value in sorted(feeds.items()) for line in
          (f"#ifndef X3_{key.upper()}_URL", f"#define X3_{key.upper()}_URL {json.dumps(value)}", "#endif")],
        "namespace DeviceProfile {",
        f'inline constexpr char LABEL[] = {json.dumps(location["label"])};',
        f'inline constexpr float LATITUDE = {float(location["latitude"])};',
        f'inline constexpr float LONGITUDE = {float(location["longitude"])};',
        f'inline constexpr bool CALENDAR = {str(calendar == "existing").lower()};',
        f'inline constexpr bool ISRAEL_TIME = {str(location["timezone"] == "Asia/Jerusalem").lower()};',
        f"inline constexpr uint32_t ID = 0x{identifier}u;",
        "inline constexpr ProfileClock::Transition TRANSITIONS[] = {",
        *[f"  {{{at}LL, {offset}}}," for at, offset in changes],
        "};",
        f"inline constexpr ProfileClock::Zone ZONE{{TRANSITIONS, {len(changes)}, {END}LL}};",
        "}",
    ]
    return "\n".join(lines) + "\n"


def write(path, content):
    if not path.exists() or path.read_bytes() != content:
        temp = path.with_suffix(".tmp")
        temp.write_bytes(content)
        temp.replace(path)


def wifi_header(path):
    template = '#pragma once\nstatic const char *WIFI_SSID = "{}";\nstatic const char *WIFI_PASSWORD = "{}";\n'
    if path is None:
        return template.format("PICSimLabWifi", "").encode()
    pattern = r'\s*(?:#pragma once\s+)?static const char\s*\*\s*WIFI_SSID\s*=\s*"({0})";\s*' \
              r'static const char\s*\*\s*WIFI_PASSWORD\s*=\s*"({0})";\s*'
    literal = r'(?:[^"\\\x00-\x1f\x7f]|\\["\\])*'
    match = re.fullmatch(pattern.format(literal), path.read_text(encoding="utf-8-sig"))
    if not match:
        raise ValueError("use the two literal declarations from the Wi-Fi example")
    ssid, password = match.groups()
    if not ssid or ssid == "YOUR_WIFI_NAME" or password == "YOUR_WIFI_PASSWORD":
        raise ValueError("set a Wi-Fi network; leave only the password empty for an open network")
    def byte_length(value):
        return len(re.sub(r'\\(["\\])', r'\1', value).encode())

    if byte_length(ssid) > 32 or byte_length(password) > 64:
        raise ValueError("Wi-Fi SSID or password is too long")
    return template.format(ssid, password).encode()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--profile", type=Path)
    parser.add_argument("--wifi", type=Path)
    args = parser.parse_args()
    try:
        location, feeds, calendar, plan = load_profile(args.profile)
        schedule = wake_schedule.generate(plan)
    except (ValueError, KeyError, OSError, OverflowError):
        parser.exit(1, "X3 profile is unreadable or has invalid location, feeds, calendar, or wake settings.\n")
    try:
        changes = transitions(ZoneInfo(location["timezone"]))
    except (ValueError, ZoneInfoNotFoundError):
        parser.exit(1, "Invalid or unavailable IANA time zone; check the zone ID and install tzdata if needed.\n")
    try:
        wifi = wifi_header(args.wifi)
    except (ValueError, OSError):
        parser.exit(1, "Wi-Fi input is invalid or unreadable; use the two literals in wifi_config.example.h.\n")
    try:
        args.out.mkdir(parents=True, exist_ok=True)
        write(args.out / "device_profile_generated.h",
              profile_header(location, feeds, calendar, changes, schedule).encode())
        write(args.out / "device_wake_schedule_generated.h", schedule.encode())
        write(args.out / "device_wifi_generated.h", wifi)
        lines, warnings = wake_schedule.summary(plan)
    except OSError:
        parser.exit(1, "Could not write generated X3 build inputs.\n")
    print("\n".join(lines + [f"Wake schedule warning: {text}" for text in warnings]))


if __name__ == "__main__":
    main()
