"""Validate wake_schedule.json and compile it into src/wake_schedule_generated.h.

Every run prints the projected timer wakes per day and the fetches per
dashboard, so the battery cost of a change is visible at build time. The slot
rules here mirror src/schedule.h; keep the two in step.
"""

import json
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
FEEDS = ("weather", "sport", "surf", "trends", "prediction", "markets", "tech", "wsl")
DAYS = ("sun", "mon", "tue", "wed", "thu", "fri", "sat")
ALL_DAYS = (1 << len(DAYS)) - 1
RANGE = re.compile(
    r"((?:[01][0-9]|2[0-3]):[0-5][0-9])-((?:[01][0-9]|2[0-3]):[0-5][0-9]|24:00)")
LEGACY = {
    "update_minutes": "dashboards.weather.interval_minutes",
    "slow_periods": "global_periods",
    "digest_minutes": "dashboards.<name>.interval_minutes",
}
WEEK = 7 * 1440


def fields(value, name, required, optional=()):
    """Checks an object's keys; keys starting with "_" are comments."""
    if not isinstance(value, dict):
        raise ValueError(f"{name} must be an object")
    keys = {key for key in value if not key.startswith("_")}
    problems = []
    if missing := set(required) - keys:
        problems.append(f"missing {', '.join(sorted(missing))}")
    if unknown := keys - set(required) - set(optional):
        moved = [f"{key} (now {LEGACY[key]})" for key in sorted(unknown) if key in LEGACY]
        problems.append("unknown " + ", ".join(moved or sorted(unknown)))
    if problems:
        raise ValueError(f"{name}: {'; '.join(problems)}")
    return value


def integer(value, name, low, high):
    if type(value) is not int or not low <= value <= high:
        raise ValueError(f"{name} must be an integer from {low} to {high}")
    return value


def boolean(value, name):
    if type(value) is not bool:
        raise ValueError(f"{name} must be true or false")
    return value


def interval(value, name, quiet):
    if type(value) is int and (value == 0 and quiet or 5 <= value <= 1440):
        return value
    allowed = "0 (quiet) or 5 to 1440" if quiet else "5 to 1440"
    raise ValueError(f"{name} must be {allowed} minutes")


def window(value, name, with_interval):
    required = ("range", "interval_minutes") if with_interval else ("range",)
    fields(value, name, required, ("days",))
    match = RANGE.fullmatch(value["range"]) if isinstance(value["range"], str) else None
    if not match:
        raise ValueError(f"{name}.range must be HH:MM-HH:MM (end may be 24:00)")
    start, end = (int(text[:2]) * 60 + int(text[3:]) for text in match.groups())
    if start == end:
        raise ValueError(f"{name}.range is empty")
    days = value.get("days", list(DAYS))
    if not isinstance(days, list) or not days:
        raise ValueError(f"{name}.days must be a non-empty list such as [\"Sat\", \"Sun\"]")
    mask = 0
    for day in days:
        key = day.lower() if isinstance(day, str) else None
        if key not in DAYS:
            raise ValueError(f"{name}.days: unknown day {day!r}; use Sun, Mon, ... Sat")
        if mask & 1 << DAYS.index(key):
            raise ValueError(f"{name}.days: {day} is listed twice")
        mask |= 1 << DAYS.index(key)
    minutes = interval(value["interval_minutes"], f"{name}.interval_minutes", True) \
        if with_interval else 0
    return {"start": start, "end": end, "days": mask, "minutes": minutes}


def parse(config):
    fields(config, "wake_schedule.json", (
        "anchor_minute", "global_periods", "dashboards", "retry_minutes",
        "unsynced_sleep_seconds", "refresh_on_power", "interactive_idle_seconds", "steady_skip",
    ))
    periods = config["global_periods"]
    if not isinstance(periods, list) or len(periods) > 16:
        raise ValueError("global_periods must be a list of at most 16 periods")
    dashboards = fields(config["dashboards"], "dashboards",
                        tuple(feed for feed in FEEDS if feed != "wsl"), ("wsl",))
    feeds, active = {}, []
    for feed in FEEDS:
        name = f"dashboards.{feed}"
        entry = fields(dashboards.get(feed, {"interval_minutes": 60}), name,
                       ("interval_minutes",), ("active",))
        hours = entry.get("active", [])
        if not isinstance(hours, list) or len(hours) > 8:
            raise ValueError(f"{name}.active must be a list of at most 8 windows")
        windows = [window(item, f"{name}.active[{i}]", False) for i, item in enumerate(hours)]
        feeds[feed] = {"minutes": interval(entry["interval_minutes"],
                                           f"{name}.interval_minutes", False),
                       "first": len(active), "active": windows}
        active.extend(windows)
    retry = config["retry_minutes"]
    if not isinstance(retry, list) or not 1 <= len(retry) <= 32:
        raise ValueError("retry_minutes must be a list of 1 to 32 integers")
    skip = fields(config["steady_skip"], "steady_skip", ("enabled", "max_sleep_minutes"))
    return {
        "anchor": integer(config["anchor_minute"], "anchor_minute", 0, 59),
        "global": [window(item, f"global_periods[{i}]", True) for i, item in enumerate(periods)],
        "feeds": feeds,
        "active": active,
        "retry": [integer(item, "retry_minutes", 1, 1440) for item in retry],
        "fallback": integer(config["unsynced_sleep_seconds"], "unsynced_sleep_seconds", 60, 86400),
        "power": boolean(config["refresh_on_power"], "refresh_on_power"),
        "idle": integer(config["interactive_idle_seconds"], "interactive_idle_seconds", 5, 600),
        "skip": boolean(skip["enabled"], "steady_skip.enabled"),
        "skip_cap": integer(skip["max_sleep_minutes"], "steady_skip.max_sleep_minutes", 1, 60),
    }


def in_window(w, minute):
    """`minute` counts local minutes from a Sunday midnight."""
    day, of_day = divmod(minute, 1440)
    today, yesterday = w["days"] >> day % 7 & 1, w["days"] >> (day - 1) % 7 & 1
    if w["start"] < w["end"]:
        return bool(today) and w["start"] <= of_day < w["end"]
    return bool(today) and of_day >= w["start"] or bool(yesterday) and of_day < w["end"]


def slot(plan, feed, minute):
    """Whether `feed` refreshes at a local minute (Schedule::slotAt)."""
    imposed = [w["minutes"] for w in plan["global"] if in_window(w, minute)]
    entry = plan["feeds"][feed]
    if 0 in imposed or entry["active"] and not any(in_window(w, minute) for w in entry["active"]):
        return False
    step, of_day = max([entry["minutes"], *imposed]), minute % 1440
    return of_day >= plan["anchor"] and (of_day - plan["anchor"]) % step == 0


def estimate(plan):
    """Timer wakes per weekday, fetches per feed and wakes weather doesn't share, for one week."""
    wakes, fetches, extra = [0] * 7, dict.fromkeys(FEEDS, 0), dict.fromkeys(FEEDS, 0)
    for minute in range(WEEK):
        due = [feed for feed in FEEDS if slot(plan, feed, minute)]
        if due:
            wakes[minute // 1440] += 1
        for feed in due:
            fetches[feed] += 1
            extra[feed] += "weather" not in due
    return wakes, fetches, extra


def summary(plan):
    """Build-time report lines and warnings; raises when weather never refreshes."""
    wakes, fetches, extra = estimate(plan)
    if not fetches["weather"]:
        raise ValueError("weather never refreshes: check global_periods and its active hours")
    per_day = lambda count: f"{count / 7:.1f}".removesuffix(".0")
    spread = "" if len(set(wakes)) == 1 else " (" + ", ".join(
        f"{DAYS[i].title()} {count}" for i, count in enumerate(wakes)) + ")"
    lines = [f"Wake schedule: {per_day(sum(wakes))} timer wakes a day{spread}; fetches a day: "
             + ", ".join(f"{feed} {per_day(fetches[feed])}" for feed in FEEDS) + "."]
    warnings = [f"{feed} never refreshes on a timer" for feed in FEEDS if not fetches[feed]]
    warnings += [f"{feed} adds {per_day(count)} wakes a day that weather doesn't share "
                 "(use a multiple of weather's interval to avoid them)"
                 for feed, count in extra.items() if count]
    return lines, warnings


def window_row(w):
    return f"{{{w['start']}, {w['end']}, {w['days']}, {w['minutes']}}}"


def generate(plan):
    joined = lambda rows: ", ".join(rows) or "{0, 0, 0, 0}"
    feeds = ", ".join(
        f"{{{entry['minutes']}, {entry['first']}, {len(entry['active'])}}}"
        for entry in plan["feeds"].values())
    return "\n".join([
        "// Generated from wake_schedule.json by tools/wake_schedule.py; do not edit.",
        "#pragma once",
        "namespace Schedule {",
        f"constexpr uint16_t ANCHOR_MINUTE = {plan['anchor']};",
        f"constexpr Window GLOBAL_PERIODS[] = {{{joined(map(window_row, plan['global']))}}};",
        f"constexpr Window ACTIVE_HOURS[] = {{{joined(map(window_row, plan['active']))}}};",
        f"constexpr FeedPlan FEED_PLANS[] = {{{feeds}}};",
        f"constexpr Plan PLAN = {{ANCHOR_MINUTE, GLOBAL_PERIODS, {len(plan['global'])}, "
        f"FEED_PLANS, ACTIVE_HOURS, {len(plan['active'])}}};",
        f"constexpr uint16_t RETRY_MINUTES[] = {{{', '.join(map(str, plan['retry']))}}};",
        f"constexpr uint32_t UNSYNCED_SLEEP_S = {plan['fallback']};",
        f"constexpr bool REFRESH_ON_POWER = {str(plan['power']).lower()};",
        f"constexpr uint32_t INTERACTIVE_IDLE_MS = {plan['idle'] * 1000};",
        f"constexpr bool STEADY_SKIP = {str(plan['skip']).lower()};",
        f"constexpr int64_t MAX_STEADY_SLEEP_S = {plan['skip_cap'] * 60};",
        "}",
        "",
    ])


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate key: {key}")
        result[key] = value
    return result


def load(path):
    return parse(json.loads(Path(path).read_text(encoding="utf-8"), object_pairs_hook=unique_object))


def main():
    try:
        plan = load(ROOT / "wake_schedule.json")
        lines, warnings = summary(plan)
        header = ROOT / "src" / "wake_schedule_generated.h"
        content = generate(plan)
        if not header.exists() or header.read_text(encoding="utf-8") != content:
            header.write_text(content, encoding="utf-8")
    except (ValueError, OSError) as error:
        raise SystemExit(f"Wake schedule error: {error}") from error
    print("\n".join(lines + [f"Wake schedule warning: {text}" for text in warnings]))


if __name__ == "__main__":
    sys.exit(main())
