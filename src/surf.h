#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "data_parse.h"
#include "sport.h"

// Surf dashboard data: a small digest (tools/surf_digest.py) parsed into a
// fixed-size report that is retained across deep sleep as is.
//
// Digest format, version 1: one flat ASCII JSON object, at most 2048 bytes.
// Longer strings are cut to the sizes below; fields added later are optional.
//   v (int, must be 1), generated (Unix time), place (PLACE)
//   start (Unix time of the first hourly value; required)
//   h  up to HOURS wave heights in cm (required), -1 if missing
//   sh up to SWELL_HOURS primary swell heights in cm starting at start, -1 if missing
//   p, ws, wd  swell periods (s), wind speeds (km/h) and the directions the
//      wind blows from (degrees), one per hour like h; -1 if missing
//   cc total cloud cover (%), one per hour like h; -1 if missing
//   cl dominant cloud layer (1 low, 2 mid, 3 high, 4 mixed); -1 if unknown
//   sd primary swell direction from (degrees), wg wind gusts (km/h); -1 if missing
//   sun "rise,set,..." Unix times, up to MAX_SUNS pairs
//   i1..i5 "id|label|value" (LABEL, VALUE): a leading "!" on the id boxes an
//      alert; '^' in the value is a degree sign; unknown ids draw no icon
//   more (int) active alerts that did not fit
//   s1, s2 "name|value|note" (SPOT_NAME, SPOT_VALUE, SPOT_NOTE)
// Change this list and the script's docstring together.
namespace Surf {
constexpr uint8_t HOURS = 30, SLOTS = 5, SPOTS = 2, MAX_SUNS = 3;
constexpr size_t PLACE = 12, LABEL = 16, VALUE = 16, SPOT_NAME = 24, SPOT_VALUE = 16,
                 SPOT_NOTE = 24;
// Fetched on its own schedule (Schedule::feedDue); older than STALE_AFTER_S,
// or the scaled limit passed to stale(), the dashboard marks it old.
constexpr int64_t STALE_AFTER_S = 3 * 3600;
constexpr uint8_t SWELL_HOURS = STALE_AFTER_S / 3600 + 1;

enum class Icon : uint8_t {
  None, SurfaceClean, SurfaceTextured, SurfaceChoppy, WindOffshore, WindCross, WindOnshore,
  Water, TrendUp, TrendSteady, TrendDown, LightDay, LightSunset, LightDark, Storm, Rip, Gust,
  Runoff, Jelly, Dust, Uv, Lifeguard, Clear, StormHeavy, StormHail, StormHeavyHail, Count
};

// Digest ids in Icon order.
constexpr const char *ICON_IDS[] = {
  "", "surface.clean", "surface.textured", "surface.choppy", "wind.offshore", "wind.cross",
  "wind.onshore", "water", "trend.up", "trend.steady", "trend.down", "light.day",
  "light.sunset", "light.dark", "storm", "rip", "gust", "runoff", "jelly", "dust", "uv",
  "lifeguard", "clear", "storm.heavy", "storm.hail", "storm.hail.heavy"};
static_assert(sizeof(ICON_IDS) / sizeof(ICON_IDS[0]) == static_cast<size_t>(Icon::Count),
              "Every icon needs a digest id");

struct Slot {
  Icon icon;
  uint8_t alert;  // Drawn boxed.
  char label[LABEL], value[VALUE];
};

struct Spot {
  char name[SPOT_NAME], value[SPOT_VALUE], note[SPOT_NOTE];
};

enum class CloudLayer : int8_t { Unknown = -1, Low = 1, Mid, High, Mixed };

struct Report {
  int64_t generated;  // Digest time (Unix).
  int64_t fetchedAt;  // Device time of the last successful fetch; 0 if never.
  int64_t start;      // Unix time of hour 0.
  int64_t suns[MAX_SUNS * 2];  // Sunrise, sunset pairs.
  int16_t height[HOURS];       // cm; -1 if missing.
  int16_t wind[HOURS];         // km/h; -1 if missing.
  int16_t direction[HOURS];    // Wind from, degrees; -1 if missing.
  int8_t period[HOURS];        // Swell period, s; -1 if missing.
  int8_t cloud[HOURS];         // Total cloud cover, %; -1 if missing.
  CloudLayer cloudLayer[HOURS];
  int16_t swellDirection[HOURS], gust[HOURS];  // Degrees from, km/h; -1 if missing.
  Slot slots[SLOTS];
  Spot spots[SPOTS];
  char place[PLACE];
  uint8_t hours, sunCount, spotCount, more, available;
  int16_t swellHeight[SWELL_HOURS];  // cm; only the near hours needed by the headline.
};

inline Icon iconOf(const char *id) {
  for (uint8_t i = 1; i < static_cast<uint8_t>(Icon::Count); i++)
    if (!strcmp(id, ICON_IDS[i])) return static_cast<Icon>(i);
  return Icon::None;
}

// Headline and hint for the empty Surf view.
inline void problemText(Sport::Problem problem, const char *&headline, const char *&hint) {
  switch (problem) {
    case Sport::Problem::NoNetwork:
      headline = "No network: surf forecast not loaded";
      hint = "Retried with the next weather update.";
      return;
    case Sport::Problem::NotFound:
      headline = "Surf feed not found (HTTP 404)";
      hint = "Check that GitHub Pages publishes surf.json.";
      return;
    case Sport::Problem::Unavailable:
      headline = "Surf feed unavailable";
      hint = "Retried with the next weather update.";
      return;
    case Sport::Problem::BadData:
      headline = "Surf feed could not be read";
      hint = "Retried with the next weather update.";
      return;
    default:
      headline = "Surf forecast not loaded yet";
      hint = "It is fetched with the weather, about once an hour.";
  }
}

inline bool stale(int64_t now, int64_t fetchedAt, int64_t generated,
                  int64_t limit = STALE_AFTER_S) {
  return fetchedAt <= 0 || now - Sport::dataTime(fetchedAt, generated) > limit;
}

// "62,-1,64" into `out`; values outside [low, high] become -1. Returns the
// count, at most `max`; an entry that is not a number ends the list.
template <typename T>
inline uint8_t parseNumbers(const char *text, T *out, uint8_t max, long low, long high) {
  uint8_t count = 0;
  while (text && *text && count < max) {
    char *end;
    const long value = strtol(text, &end, 10);
    if (end == text || (*end && *end != ',')) break;
    out[count++] = static_cast<T>(value >= low && value <= high ? value : -1);
    text = *end ? end + 1 : end;
  }
  return count;
}

// Splits "a|b|c" into up to three cut fields; false without two separators.
inline bool splitThree(const char *text, char *a, size_t na, char *b, size_t nb, char *c,
                       size_t nc) {
  const char *first = strchr(text, '|');
  const char *second = first ? strchr(first + 1, '|') : nullptr;
  if (!second) return false;
  snprintf(a, na, "%.*s", static_cast<int>(first - text), text);
  snprintf(b, nb, "%.*s", static_cast<int>(second - first - 1), first + 1);
  snprintf(c, nc, "%s", second + 1);
  return true;
}

// Parses a version 1 digest. A missing version, start or heights rejects it.
inline bool parse(const char *json, Report &report) {
  int64_t version = 0, number = 0;
  Report r = {};
  char text[256];
  if (!Sport::intValue(json, "v", version) || version != 1 ||
      !Sport::intValue(json, "start", r.start) || r.start <= 0 ||
      !Sport::stringValue(json, "h", text, sizeof(text)))
    return false;
  for (uint8_t i = 0; i < HOURS; i++) {
    r.height[i] = r.wind[i] = r.direction[i] = r.period[i] = r.cloud[i] =
        r.swellDirection[i] = r.gust[i] = -1;
    r.cloudLayer[i] = CloudLayer::Unknown;
  }
  for (int16_t &height : r.swellHeight) height = -1;
  r.hours = parseNumbers(text, r.height, HOURS, 0, 3000);
  if (!r.hours) return false;
  if (Sport::stringValue(json, "sh", text, sizeof(text)))
    parseNumbers(text, r.swellHeight, SWELL_HOURS, 0, 3000);
  if (Sport::stringValue(json, "p", text, sizeof(text)))
    parseNumbers(text, r.period, HOURS, 0, 30);
  if (Sport::stringValue(json, "ws", text, sizeof(text)))
    parseNumbers(text, r.wind, HOURS, 0, 300);
  if (Sport::stringValue(json, "wd", text, sizeof(text)))
    parseNumbers(text, r.direction, HOURS, 0, 360);
  if (Sport::stringValue(json, "cc", text, sizeof(text)))
    parseNumbers(text, r.cloud, HOURS, 0, 100);
  if (Sport::stringValue(json, "cl", text, sizeof(text)))
    parseNumbers(text, r.cloudLayer, HOURS, 1, 4);
  if (Sport::stringValue(json, "sd", text, sizeof(text)))
    parseNumbers(text, r.swellDirection, HOURS, 0, 360);
  if (Sport::stringValue(json, "wg", text, sizeof(text)))
    parseNumbers(text, r.gust, HOURS, 0, 300);
  if (Sport::intValue(json, "generated", number)) r.generated = number;
  if (!Sport::stringValue(json, "place", r.place, sizeof(r.place))) r.place[0] = '\0';
  if (Sport::stringValue(json, "sun", text, sizeof(text))) {
    int64_t times[MAX_SUNS * 2];
    uint8_t count = 0;
    for (const char *at = text; *at && count < MAX_SUNS * 2;) {
      char *end;
      times[count++] = strtoll(at, &end, 10);
      if (end == at || (*end && *end != ',')) { count--; break; }
      at = *end ? end + 1 : end;
    }
    for (uint8_t i = 0; i + 1 < count; i += 2) {
      if (times[i] <= 0 || times[i + 1] <= times[i]) continue;
      r.suns[2 * r.sunCount] = times[i];
      r.suns[2 * r.sunCount + 1] = times[i + 1];
      r.sunCount++;
    }
  }
  for (uint8_t i = 0; i < SLOTS; i++) {
    char key[4] = {'i', static_cast<char>('1' + i), '\0'}, id[24];
    Slot &slot = r.slots[i];
    if (!Sport::stringValue(json, key, text, sizeof(text)) ||
        !splitThree(text, id, sizeof(id), slot.label, sizeof(slot.label), slot.value,
                    sizeof(slot.value)))
      continue;
    slot.alert = id[0] == '!';
    if (!strcmp(id + slot.alert, "shark")) {
      slot = {};
      continue;
    }
    slot.icon = iconOf(id + slot.alert);
  }
  for (uint8_t i = 0; i < SPOTS; i++) {
    char key[4] = {'s', static_cast<char>('1' + i), '\0'};
    Spot &spot = r.spots[r.spotCount];
    if (Sport::stringValue(json, key, text, sizeof(text)) &&
        splitThree(text, spot.name, sizeof(spot.name), spot.value, sizeof(spot.value),
                   spot.note, sizeof(spot.note)) && spot.name[0])
      r.spotCount++;
    else
      spot = {};
  }
  if (Sport::intValue(json, "more", number) && number > 0) r.more = number > 99 ? 99 : number;
  r.available = 1;
  report = r;
  return true;
}

// Index of the hour containing `now`, or 0 before the first one or without a
// clock; may be past the last hour when the digest is old.
inline uint8_t firstHour(const Report &report, int64_t now) {
  if (now <= report.start) return 0;
  const int64_t hours = (now - report.start) / 3600;
  return hours > 255 ? 255 : static_cast<uint8_t>(hours);
}

inline void heightText(int cm, char *out, size_t size) {
  if (cm > 0 && cm < 10) {
    snprintf(out, size, "<0.1 m");
  } else {
    const int tenths = (cm + 5) / 10;
    snprintf(out, size, "%d.%d m", tenths / 10, tenths % 10);
  }
}

inline bool primarySwellSummary(const Report &r, int64_t now, char *out, size_t size) {
  const uint8_t hour = firstHour(r, now);
  if (now < r.start || hour >= r.hours || hour >= SWELL_HOURS || r.swellHeight[hour] < 0)
    return false;
  char height[12];
  heightText(r.swellHeight[hour], height, sizeof(height));
  if (r.period[hour] > 0)
    snprintf(out, size, "Primary swell %s / %d s", height, static_cast<int>(r.period[hour]));
  else
    snprintf(out, size, "Primary swell %s", height);
  return true;
}

inline void forecastSummary(const Report &r, int64_t now, char *out, size_t size) {
  const uint8_t hour = firstHour(r, now);
  if (now < r.start || hour >= r.hours || (r.height[hour] < 0 && r.wind[hour] < 0)) {
    snprintf(out, size, "Current forecast unavailable");
    return;
  }

  char wave[24] = "", wind[32] = "";
  const int height = r.height[hour], speed = r.wind[hour], direction = r.direction[hour];
  if (height >= 0) {
    char amount[12];
    heightText(height, amount, sizeof(amount));
    snprintf(wave, sizeof(wave), "%s waves", amount);
  }
  if (speed == 0) {
    snprintf(wind, sizeof(wind), "%s wind", *wave ? "calm" : "Calm");
  } else if (speed > 0) {
    const char *bearing = direction >= 0 ? DataParse::windDirectionName(direction) : nullptr;
    if (bearing && !strcmp(r.place, "HILTON")) {
      // Hilton faces west: wind from the sea is onshore, from land offshore.
      const char *relation = direction >= 225 && direction <= 315 ? "onshore" :
                             direction >= 45 && direction <= 135 ? "offshore" : "cross-shore";
      if (*wave) snprintf(wind, sizeof(wind), "%d km/h %s", speed, relation);
      else snprintf(wind, sizeof(wind), "Wind %d km/h %s", speed, relation);
    } else if (bearing) {
      snprintf(wind, sizeof(wind), "%s wind %d km/h", bearing, speed);
    } else {
      snprintf(wind, sizeof(wind), "%s %d km/h", *wave ? "wind" : "Wind", speed);
    }
  }
  snprintf(out, size, "%s%s%s", wave, *wave && *wind ? ", " : "", wind);
}

// --- Retained copy -----------------------------------------------------------

constexpr uint32_t MAGIC = 0x53524635;  // "SRF5"

struct Snapshot {
  uint32_t magic, checksum;
  Report report;
};

static_assert(sizeof(Snapshot) <= 800, "Surf RTC cache exceeds its memory budget");

inline uint32_t checksum(const Report &report) {
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&report);
  uint32_t result = 2166136261U;
  for (size_t i = 0; i < sizeof(report); i++) {
    result ^= bytes[i];
    result *= 16777619U;
  }
  return result;
}

inline bool valid(const Report &r) {
  if (r.hours > HOURS || r.sunCount > MAX_SUNS || r.spotCount > SPOTS ||
      !Sport::terminated(r.place))
    return false;
  for (int16_t height : r.swellHeight)
    if (height < -1 || height > 3000) return false;
  for (const Slot &s : r.slots)
    if (s.icon >= Icon::Count || s.alert > 1 || !Sport::terminated(s.label) ||
        !Sport::terminated(s.value))
      return false;
  for (const Spot &s : r.spots)
    if (!Sport::terminated(s.name) || !Sport::terminated(s.value) || !Sport::terminated(s.note))
      return false;
  return true;
}

inline void save(Snapshot &snapshot, const Report &report) {
  memset(&snapshot, 0, sizeof(snapshot));
  snapshot.report = report;
  snapshot.checksum = checksum(snapshot.report);
  snapshot.magic = MAGIC;
}

inline bool restore(const Snapshot &snapshot, Report &report) {
  if (snapshot.magic != MAGIC || snapshot.checksum != checksum(snapshot.report) ||
      !valid(snapshot.report))
    return false;
  report = snapshot.report;
  return true;
}
}  // namespace Surf
