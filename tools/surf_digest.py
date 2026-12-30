"""Build surf.json, the digest shown on the X3 Surf dashboard.

Reads Open-Meteo's free marine, forecast and air-quality APIs (CC BY 4.0,
https://open-meteo.com/en/licence) and writes one small, flat, ASCII-only JSON
object that the firmware parses (see src/surf.h):

  place        title of the local spot ("HILTON")
  start        Unix time of the first hourly value (a whole UTC hour)
  h            HOURS offshore significant wave heights in cm, -1 if missing
  p            HOURS primary swell periods in seconds, -1 if missing
  sh           SWELL_HOURS primary swell heights in cm, aligned to h; -1 if missing
  ws, wd       HOURS wind speeds (km/h) and directions it blows from, -1
  cc           HOURS total cloud cover percentages, -1 if missing
  cl           HOURS dominant cloud layer: 1 low, 2 mid, 3 high, 4 mixed, -1 unknown
  sd, wg       HOURS primary swell directions from (degrees) and gusts (km/h), -1
  sun          sunrise,sunset pairs (Unix time) for the days covered
  i1..i5       icon slots "id|label|value"; a leading "!" boxes an alert.
               Slots 1-3 are fixed (surface, wind vs beach, water); 4-5 the
               two highest-priority alerts, else the fallbacks below
  more         active alerts that did not fit
  s1, s2       best spots now "name|value|note"; omitted when unavailable

All heights are modeled offshore wave heights, not breaking-wave
heights, and every rule below is a dashboard heuristic, not a safety warning.
The thresholds are starting points: tune them against real Hilton days.

The keys and their size limits are listed at the top of src/surf.h; change
both together.

Usage: python tools/surf_digest.py --output site/surf.json
Standard library only. On failure the output file is left untouched.
"""
import argparse
import json
import math
import os
import sys
import time
import urllib.parse
import urllib.request
from datetime import datetime
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from weather_codes import load_catalog

MARINE = "https://marine-api.open-meteo.com/v1/marine"
FORECAST = "https://api.open-meteo.com/v1/forecast"
AIR = "https://air-quality-api.open-meteo.com/v1/air-quality"

HOURS = 30  # From the current UTC hour; the device starts at its own hour.
SWELL_HOURS = 4  # Current-hour detail through the firmware's three-hour freshness window.
PLACE = "HILTON"
# Just offshore of Tel Aviv's Hilton beach, which faces west.
HOME_LAT, HOME_LON, HOME_FACING = 32.09, 34.75, 270
HOME_ZONE = "Asia/Jerusalem"

# Fixed slots.
CLEAN_WIND_KMH, CLEAN_WIND_WAVE = 10, 0.2
CHOPPY_WIND_KMH, CHOPPY_WIND_WAVE = 20, 0.5
NO_SUIT_C, SPRING_SUIT_C = 24, 19
# Alerts, in priority order (see ALERTS below).
WEATHER_CODES = load_catalog()
GUST_KMH = 40
RUNOFF_MM = 10           # Rain over the last 48 hours.
DUST_UG_M3 = 50          # Matches the weather dashboard's dust tag.
UV_ALERT = 8
JELLYFISH_MONTHS = (6, 7, 8)
# Approximate Israeli lifeguard season and hours; not verified per beach.
LIFEGUARD_MONTHS = (5, 6, 7, 8, 9, 10)
LIFEGUARD_HOURS = (7, 19)
TREND_M, TREND_HOURS = 0.2, 6
SUNSET_SOON_S = 3600

# Best spots: name, region, lat, lon, direction the beach faces (degrees).
# Points sit just offshore so the marine model has a sea cell.
SPOTS = [
    ("Ericeira, Portugal", "Europe", 38.97, -9.45, 285),
    ("Peniche, Portugal", "Europe", 39.35, -9.40, 250),
    ("Nazare, Portugal", "Europe", 39.60, -9.10, 270),
    ("Hossegor, France", "Europe", 43.67, -1.47, 280),
    ("Biarritz, France", "Europe", 43.48, -1.58, 300),
    ("Mundaka, Spain", "Europe", 43.42, -2.70, 350),
    ("Bundoran, Ireland", "Europe", 54.48, -8.30, 300),
    ("Thurso, Scotland", "Europe", 58.62, -3.52, 0),
    ("Taghazout, Morocco", "Africa", 30.55, -9.75, 260),
    ("Skeleton Bay, Namibia", "Africa", -22.70, 14.45, 270),
    ("Jeffreys Bay, S.Africa", "Africa", -34.05, 24.95, 135),
    ("Pipeline, Oahu", "Hawaii", 21.67, -158.06, 330),
    ("Waimea Bay, Oahu", "Hawaii", 21.65, -158.08, 315),
    ("Honolua Bay, Maui", "Hawaii", 21.02, -156.65, 330),
    ("Mavericks, California", "North America", 37.49, -122.51, 270),
    ("Steamer Lane, Calif.", "North America", 36.95, -122.03, 180),
    ("Malibu, California", "North America", 34.03, -118.68, 190),
    ("Trestles, California", "North America", 33.38, -117.60, 225),
    ("Outer Banks, N.C.", "North America", 35.25, -75.50, 100),
    ("Puerto Escondido, MX", "Central America", 15.85, -97.07, 210),
    ("Pavones, Costa Rica", "Central America", 8.38, -83.15, 210),
    ("Rincon, Puerto Rico", "Caribbean", 18.36, -67.28, 300),
    ("Montanita, Ecuador", "South America", -1.82, -80.77, 270),
    ("Chicama, Peru", "South America", -7.70, -79.45, 290),
    ("Punta de Lobos, Chile", "South America", -34.43, -72.06, 270),
    ("Florianopolis, Brazil", "South America", -27.62, -48.40, 90),
    ("Uluwatu, Bali", "Indonesia", -8.82, 115.08, 225),
    ("G-Land, Java", "Indonesia", -8.75, 114.35, 190),
    ("Mentawai, Sumatra", "Indonesia", -2.10, 99.55, 225),
    ("Cloud 9, Siargao", "Asia", 9.81, 126.17, 90),
    ("Shonan, Japan", "Asia", 35.30, 139.48, 180),
    ("Arugam Bay, Sri Lanka", "Indian Ocean", 6.84, 81.84, 100),
    ("Pasta Point, Maldives", "Indian Ocean", 4.32, 73.60, 120),
    ("Snapper Rocks, Aus.", "Australia", -28.16, 153.55, 45),
    ("Bells Beach, Aus.", "Australia", -38.37, 144.29, 160),
    ("Margaret River, Aus.", "Australia", -33.97, 114.98, 260),
    ("Raglan, New Zealand", "Pacific", -37.80, 174.83, 270),
    ("Teahupoo, Tahiti", "Pacific", -17.87, -149.27, 200),
    ("Cloudbreak, Fiji", "Pacific", -17.88, 177.18, 220),
]

COMPASS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]


def fetch(url, params, attempts=3):
    query = urllib.parse.urlencode(params, safe=",")
    request = urllib.request.Request(f"{url}?{query}", headers={"User-Agent": "xteink-x3-dashboard"})
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                return json.load(response)
        except Exception:
            if attempt + 1 == attempts:
                raise
            time.sleep(2 * (attempt + 1))
    return None


def angle(a, b):
    """Smallest difference between two directions, 0-180 degrees."""
    d = abs(a - b) % 360
    return 360 - d if d > 180 else d


def compass(degrees):
    return COMPASS[int((degrees % 360) / 45 + 0.5) % 8]


def ascii_text(text, size):
    return text.encode("ascii", "replace").decode()[: size - 1]


def at(series, index):
    return series[index] if series and 0 <= index < len(series) else None


# --- Fixed slots -------------------------------------------------------------

def surface(wind_kmh, wave_m, wind_wave_m):
    if wind_kmh is None:
        return "", "Surface"
    if wind_kmh >= CHOPPY_WIND_KMH:
        return "surface.choppy", "Choppy"
    if wave_m is None or wind_wave_m is None or (wave_m == 0 and wind_wave_m > 0):
        return "", "Surface"
    share = wind_wave_m / wave_m if wave_m > 0 else 0
    if share >= CHOPPY_WIND_WAVE:
        return "surface.choppy", "Choppy"
    if wind_kmh < CLEAN_WIND_KMH and share < CLEAN_WIND_WAVE:
        return "surface.clean", "Clean"
    return "surface.textured", "Textured"


def wind_relation(wind_from, facing):
    """offshore, onshore or cross for wind blowing from `wind_from`."""
    if angle(wind_from, facing) <= 45:
        return "onshore"
    if angle(wind_from, (facing + 180) % 360) <= 45:
        return "offshore"
    return "cross"


def wetsuit(sea_c):
    if sea_c >= NO_SUIT_C:
        return "no suit"
    return "3/2" if sea_c >= SPRING_SUIT_C else "4/3"


# --- Alerts and fallbacks ----------------------------------------------------

def rip_risk(wave_m, period_s, swell_from, facing=HOME_FACING):
    """None, "Moderate" or "High": an estimate, not an official warning."""
    if wave_m is None or swell_from is None or angle(swell_from, facing) > 60:
        return None
    period_s = period_s or 0
    if wave_m >= 1.5 or (wave_m >= 1.0 and period_s >= 9):
        return "High"
    if wave_m >= 0.8 and period_s >= 6:
        return "Moderate"
    return None


def lifeguard_on(month, hour):
    return month in LIFEGUARD_MONTHS and LIFEGUARD_HOURS[0] <= hour < LIFEGUARD_HOURS[1]


def strongest_storm(codes):
    storms = (WEATHER_CODES.get(code) for code in codes)
    return max((c for c in storms if c and c["family"] == "Thunderstorm"),
               key=lambda c: (c["hail"] == "Heavy", c["severity"] == "Heavy",
                              c["hail"] == "Light"), default=None)


def alerts(c):
    """Active alerts, highest priority first, from the conditions `c`."""
    found = []
    if storm := c["storm"]:
        if storm["hail"] != "None":
            icon = "storm.hail.heavy" if storm["hail"] == "Heavy" else "storm.hail"
        elif storm["severity"] == "Heavy":
            icon = "storm.heavy"
        else:
            icon = "storm"
        found.append((icon, storm["surf_label"], "Next 3 h"))
    if c["rip"]:
        found.append(("rip", "Rip risk", c["rip"]))
    if c["gust"] is not None and c["gust"] >= GUST_KMH:
        found.append(("gust", "Gusts", f"{round(c['gust'])} km/h"))
    if c["rain48"] is not None and c["rain48"] >= RUNOFF_MM:
        found.append(("runoff", "After rain", f"{round(c['rain48'])} mm"))
    if c["month"] in JELLYFISH_MONTHS:
        found.append(("jelly", "Jellyfish", "Season"))
    if c["dust"] is not None and c["dust"] >= DUST_UG_M3:
        found.append(("dust", "Dust", f"{round(c['dust'])} ug/m3"))
    if c["daylight"] and c["uv"] is not None and c["uv"] >= UV_ALERT:
        found.append(("uv", f"UV {round(c['uv'])}", "Peak today"))
    if (c["daylight"] and not lifeguard_on(c["month"], c["hour"]) and
            ((c["wave"] or 0) >= 1.0 or c["rip"])):
        found.append(("lifeguard", "Lifeguard", "Est. off duty"))
    return found


def trend(heights, index):
    now = at(heights, index)
    ahead = [h for h in heights[index + 1:index + 1 + TREND_HOURS] if h is not None]
    if now is None or not ahead:
        return None
    peak, low = max(ahead), min(ahead)
    if peak - now >= TREND_M:
        hour = heights.index(peak, index + 1)
        return ("trend.up", "Building", f"{peak:.1f} m in {hour - index} h")
    if now - low >= TREND_M:
        return ("trend.down", "Dropping", f"{low:.1f} m in {TREND_HOURS} h")
    return ("trend.steady", "Steady", f"{now:.1f} m")


def daylight(now, suns, clock):
    for rise, sunset in suns:
        if rise <= now < sunset:
            if sunset - now <= SUNSET_SOON_S:
                return ("light.sunset", "Sunset", f"At {clock(sunset)}")
            return ("light.day", "Daylight", f"To {clock(sunset)}")
        if now < rise:
            return ("light.dark", "Dark", f"Rise {clock(rise)}")
    return None


def bottom_slots(active, fallbacks):
    """Two alert slots and the count of active alerts that did not fit."""
    shown = [("!" + a[0], a[1], a[2]) for a in active[:2]]
    for item in fallbacks:
        if len(shown) == 2:
            break
        if item:
            shown.append(item)
    while len(shown) < 2:
        shown.append(("clear", "All clear", "No alerts"))
    return shown, max(0, len(active) - 2)


# --- Best spots --------------------------------------------------------------

def spot_score(wave, period, swell_from, wind, wind_from, facing):
    """A heuristic score, higher is better; None when not surfable data."""
    if wave is None or period is None or wave < 0.5:
        return None
    score = min(wave, 2.5) / 2.5 * 4 - max(0.0, wave - 4) * 2
    score += min(max(period - 6, 0), 10) / 10 * 3
    if swell_from is not None:
        score += max(0.0, math.cos(math.radians(angle(swell_from, facing)))) * 2
    if wind is not None and wind_from is not None:
        relation = wind_relation(wind_from, facing)
        if wind < 8:
            score += 1.5
        elif relation == "offshore":
            score += 2
        elif relation == "onshore":
            score -= min(wind / 10, 3)
        else:
            score -= wind / 30
    return score


def best_spots(rows, count=2):
    """Top `count` rows by score from different regions."""
    picked, regions = [], set()
    for row in sorted((r for r in rows if r["score"] is not None), key=lambda r: -r["score"]):
        if row["region"] in regions:
            continue
        picked.append(row)
        regions.add(row["region"])
        if len(picked) == count:
            break
    return picked


def spot_rows(now):
    lats = ",".join(str(s[2]) for s in SPOTS)
    lons = ",".join(str(s[3]) for s in SPOTS)
    marine = fetch(MARINE, {"latitude": lats, "longitude": lons,
                            "current": "wave_height,swell_wave_period,swell_wave_direction"})
    weather = fetch(FORECAST, {"latitude": lats, "longitude": lons, "timezone": "auto",
                               "current": "wind_speed_10m,wind_direction_10m,is_day"})
    if isinstance(marine, dict):
        marine = [marine]
    if isinstance(weather, dict):
        weather = [weather]
    rows = []
    for spot, m, w in zip(SPOTS, marine, weather):
        name, region, _, _, facing = spot
        mc, wc = m.get("current", {}), w.get("current", {})
        if not wc.get("is_day"):
            continue
        wave, period = mc.get("wave_height"), mc.get("swell_wave_period")
        wind, wind_from = wc.get("wind_speed_10m"), wc.get("wind_direction_10m")
        score = spot_score(wave, period, mc.get("swell_wave_direction"), wind, wind_from, facing)
        local = local_time(now, w.get("utc_offset_seconds", 0))
        relation = "light wind" if wind is not None and wind < 8 else \
            wind_relation(wind_from, facing) if wind_from is not None else ""
        rows.append({"name": name, "region": region, "score": score,
                     "value": f"{wave:.1f} m  {round(period)} s" if score is not None else "",
                     "note": f"{relation}  {local.tm_hour:02d}:{local.tm_min:02d}".strip()})
    return rows


# --- Digest ------------------------------------------------------------------

def local_time(t, offset):
    """Home-zone time for Unix time `t`, with the offset in effect at `t` (a
    sunrise after a clock change gets the new one). Falls back to the API's
    single `offset` in seconds when the time-zone database is missing."""
    try:
        return datetime.fromtimestamp(t, ZoneInfo(HOME_ZONE)).timetuple()
    except ZoneInfoNotFoundError:
        return time.gmtime(t + offset)


def numbers(values, scale=1):
    return ",".join("-1" if v is None else str(round(v * scale)) for v in values)


def series(data, key, times, start):
    """Values of `key` for each hour from `start`, by Unix time."""
    hourly = data.get("hourly", {})
    by_time = dict(zip(hourly.get("time", []), hourly.get(key, [])))
    return [by_time.get(start + i * 3600) for i in range(times)]


def cloud_layer(low, mid, high):
    layers = (low, mid, high)
    if any(v is None or not 0 <= v <= 100 for v in layers):
        return None
    top, second, _ = sorted(layers, reverse=True)
    if top < 15:
        return None
    return 4 if top - second < 10 else layers.index(top) + 1


def build(now):
    start = now - now % 3600
    marine = fetch(MARINE, {
        "latitude": HOME_LAT, "longitude": HOME_LON, "timeformat": "unixtime", "forecast_days": 3,
        "hourly": "wave_height,wind_wave_height,swell_wave_height,swell_wave_period,swell_wave_direction,"
                  "sea_surface_temperature"})
    weather = fetch(FORECAST, {
        "latitude": HOME_LAT, "longitude": HOME_LON, "timeformat": "unixtime", "timezone": HOME_ZONE,
        "past_days": 2, "forecast_days": 3, "daily": "sunrise,sunset,uv_index_max",
        "hourly": "wind_speed_10m,wind_direction_10m,wind_gusts_10m,weather_code,precipitation,"
                  "cloud_cover,cloud_cover_low,cloud_cover_mid,cloud_cover_high"})
    try:
        # Two days: one UTC day ends at 23:00 UTC, before the late runs' dust window.
        air = fetch(AIR, {"latitude": HOME_LAT, "longitude": HOME_LON, "timeformat": "unixtime",
                          "forecast_days": 2, "hourly": "dust"})
    except Exception:
        air = {}
    offset = weather.get("utc_offset_seconds", 0)

    def clock(t):
        local = local_time(t, offset)
        return f"{local.tm_hour:02d}:{local.tm_min:02d}"

    heights = series(marine, "wave_height", HOURS, start)
    if sum(h is not None for h in heights) < HOURS // 2:
        raise RuntimeError("Hilton wave heights missing")
    periods = series(marine, "swell_wave_period", HOURS, start)
    speeds = series(weather, "wind_speed_10m", HOURS, start)
    directions = series(weather, "wind_direction_10m", HOURS, start)
    swell_directions = series(marine, "swell_wave_direction", HOURS, start)
    gust_speeds = series(weather, "wind_gusts_10m", HOURS, start)
    cloud_layers = zip(*(series(weather, f"cloud_cover_{level}", HOURS, start)
                         for level in ("low", "mid", "high")))
    daily = weather.get("daily", {})
    suns = [(r, s) for r, s in zip(daily.get("sunrise", []), daily.get("sunset", [])) if s > start - 86400]

    # Conditions for the hour shown first after the :52 run.
    index = 1 if now % 3600 >= 1800 else 0
    ref = start + index * 3600
    wave = at(heights, index)
    wind = at(speeds, index)
    wind_from = at(directions, index)
    wind_wave = at(series(marine, "wind_wave_height", HOURS, start), index)
    sea = at(series(marine, "sea_surface_temperature", HOURS, start), index)
    swell_from = at(swell_directions, index)
    codes = series(weather, "weather_code", 3, ref)
    gusts = [g for g in gust_speeds[index:index + 3] if g is not None]
    rain = [r for r in series(weather, "precipitation", 48, ref - 48 * 3600) if r is not None]
    dust = [d for d in series(air, "dust", 3, ref) if d is not None]
    local = local_time(ref, offset)
    today = next((u for t, u in zip(daily.get("time", []), daily.get("uv_index_max", []))
                  if t <= ref < t + 86400), None)
    is_day = any(r <= ref < s for r, s in suns)

    slots = []
    kind, label = surface(wind, wave, wind_wave)
    slots.append((kind, label, f"{round(wind)} km/h" if kind and wind is not None else "Unknown"))
    if wind is None or wind_from is None:
        slots.append(("", "Wind", "Unknown"))
    else:
        relation = wind_relation(wind_from, HOME_FACING)
        slots.append((f"wind.{relation}", relation.title(),
                      f"{compass(wind_from)} {round(wind)} km/h"))
    suit = "" if sea is None or wetsuit(sea) == "no suit" else f" {wetsuit(sea)}"
    slots.append(("water", "Water", f"{round(sea)}^C{suit}") if sea is not None
                 else ("water", "Water", "Unknown"))
    conditions = {
        "storm": strongest_storm(codes),
        "rip": rip_risk(wave, at(periods, index), swell_from),
        "gust": max(gusts) if gusts else None,
        "rain48": sum(rain) if rain else None,
        "dust": max(dust) if dust else None,
        "uv": today, "daylight": is_day, "wave": wave,
        "month": local.tm_mon, "hour": local.tm_hour,
    }
    active = alerts(conditions)
    extra, more = bottom_slots(active, [trend(heights, index), daylight(ref, suns, clock)])
    slots += extra

    digest = {
        "v": 1, "generated": now, "place": PLACE, "start": start,
        "h": numbers(heights, 100), "p": numbers(periods),
        "sh": numbers(series(marine, "swell_wave_height", SWELL_HOURS, start), 100),
        "ws": numbers(speeds),
        "wd": numbers(directions), "cc": numbers(series(weather, "cloud_cover", HOURS, start)),
        "cl": numbers([cloud_layer(*layers) for layers in cloud_layers]),
        "sd": numbers(swell_directions), "wg": numbers(gust_speeds),
        "sun": ",".join(f"{r},{s}" for r, s in suns[:3]),
        "more": more, "src": "Open-Meteo",
    }
    for i, (kind, label, value) in enumerate(slots, 1):
        digest[f"i{i}"] = f"{kind}|{ascii_text(label, 16)}|{ascii_text(value, 16)}"
    try:
        for i, row in enumerate(best_spots(spot_rows(now)), 1):
            digest[f"s{i}"] = f"{ascii_text(row['name'], 24)}|{row['value']}|{ascii_text(row['note'], 24)}"
    except Exception as error:
        print(f"Best spots unavailable: {error}", file=sys.stderr)
    return digest


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    digest = build(int(time.time()))
    text = json.dumps(digest, ensure_ascii=True, separators=(",", ":"))
    if len(text) > 2048:
        raise RuntimeError(f"surf.json is {len(text)} bytes, over the device's 2048")
    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
    temporary = args.output + ".tmp"
    with open(temporary, "w", encoding="ascii") as out:
        out.write(text)
    os.replace(temporary, args.output)
    print(f"Wrote {args.output} ({len(text)} bytes)")


if __name__ == "__main__":
    main()
