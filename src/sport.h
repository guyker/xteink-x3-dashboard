#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ATP tennis dashboard data: a small digest (tools/tennis_digest.py) parsed
// into a fixed-size report that is retained across deep sleep as is.
//
// Digest format, version 1: one flat ASCII JSON object, at most 4096 bytes.
// Longer strings are cut to the sizes below; fields added later are optional.
//   v (int, must be 1), generated (Unix time), year (season of the strip)
//   story (STORY)                         newest headline; required
//   e_title (TITLE), e_name (NAME; required), e_sub, e_round (NAME),
//   e_match, e_more (LINE), e_start "YYYY-MM-DD", e_surface
//   hard|clay|grass|indoor, e_match_utc (Unix time, 0 if none),
//   e_score (SHORT, live set scores), e_champ (NAME, defending champion),
//   e_left, e_total (Grand Slam singles matches left and in all)
//   e_temp, e_rain (ints, venue's highest C and rain chance; absent if unknown)
//   e_h2h "3-1" (H2H)                     the featured match's head-to-head
//   e_edge (int, 1-100)                   model chance for the first player
//   p_* and x_*: _title (TITLE), _big (BIG), _line (NAME), _detail (LINE)
//   p_path, x_score (LINE)                path to the title; a match score
//   p_model (LINE)                        how the model's pick did (champion)
//   p_change (LINE)                       biggest title chance move and context
//   p_bars "Name:percent,..."             MAX_BARS title chances, best first
//   p_trend "+6"                          change of the best chance
//   p_draw "Name:percent,..."             2, 4 or 8 players in match pairs:
//                                         win chance, 100 won, 0 lost
//   p_race "Name:points,..."              MAX_RUNGS Race places from p_race_from
//   x_ladder "Name:points,..."            MAX_RUNGS top-ranked players
//   segments "surface:from-to,..."        days of the year, MAX_SEGMENTS
//   markers  "LABEL:day,..."              labels up to 7 letters, MAX_MARKERS
//   winners  "LABEL:TAG,..."              3-letter champions of the markers
//   note (NOTE)                           the bottom line
// Names in lists are at most LABEL - 1 characters and contain no ':' or ','.
// Change this list and the script's docstring together.
namespace Sport {
enum class Surface : uint8_t { Unknown, Hard, Clay, Grass, Indoor };

constexpr size_t TITLE = 16, BIG = 8, NAME = 28, LINE = 40, STORY = 100, SHORT = 16,
                 NOTE = 64, LABEL = 16, H2H = 8;
constexpr uint8_t MAX_SEGMENTS = 8, MAX_MARKERS = 6, MAX_BARS = 3, MAX_RUNGS = 4,
                  MAX_DRAW = 8;
constexpr uint8_t NO_RAIN = 255;
constexpr int64_t STALE_AFTER_S = 3 * 3600;

// Tile 1: the next tournament, or during one its next featured match.
struct EventTile {
  char title[TITLE], name[NAME], sub[NAME], round[NAME], match[LINE], more[LINE];
  char score[SHORT], champion[NAME], h2h[H2H];
  int64_t matchUtc;  // Unix time of the featured match; 0 without one.
  int32_t startDay;  // Start date as days since 1970-01-01; -1 if unknown.
  uint8_t left, total;  // Grand Slam matches left and in all; 0 outside one.
  Surface surface;
  uint8_t hasTemperature, rain;  // Venue weather; rain is NO_RAIN when unknown.
  int8_t temperature;            // Highest of the day, degrees C.
  uint8_t edge;                  // First player's win chance; 0 on older digests.
};

// Tiles 2 and 3: a big value with a line, a detail, a foot and a last line.
struct InfoTile {
  char title[TITLE], big[BIG], line[NAME], detail[LINE], foot[LINE], tail[LINE];
};

struct Bar {
  char name[LABEL];
  uint8_t percent;
};

struct Rung {
  char name[LABEL];
  uint32_t points;
};

struct Segment {
  uint16_t from, to;  // Days of the year, 1-based and inclusive.
  Surface surface;
};

struct Marker {
  uint16_t day;
  char label[8];
  char winner[4];  // Champion's tag once decided, else empty.
};

struct Report {
  int64_t generated;  // Digest time (Unix).
  int64_t fetchedAt;  // Device time of the last successful fetch; 0 if never.
  int32_t year;       // Season of the surface strip.
  char story[STORY];
  EventTile event;
  InfoTile pick, extra;
  char pickChange[LINE];
  Bar bars[MAX_BARS];     // Title chances; drawn as bars with 2 or more.
  Bar draw[MAX_DRAW];     // The draw from the quarter-finals; replaces the bars.
  Rung rungs[MAX_RUNGS];  // Top-ranked players; tile 3 is a ladder with 2 or more.
  Rung race[MAX_RUNGS];   // Race places from raceFrom; tile 2 lists them.
  Segment segments[MAX_SEGMENTS];
  Marker markers[MAX_MARKERS];
  char note[NOTE];
  int8_t trend;  // Change of the best title chance, percentage points.
  uint8_t barCount, drawCount, rungCount, raceCount, raceFrom, segmentCount, markerCount,
      available;
};

// Why the latest digest fetch failed; shown while no digest has been loaded.
enum class Problem : uint8_t { NotTried, None, NoNetwork, NotFound, Unavailable, BadData };

inline Problem problemFor(bool network, int httpStatus, bool parsed) {
  if (!network) return Problem::NoNetwork;
  if (httpStatus == 404) return Problem::NotFound;
  if (httpStatus != 200) return Problem::Unavailable;
  return parsed ? Problem::None : Problem::BadData;
}

// Headline and hint for the empty Sport view.
inline void problemText(Problem problem, const char *&headline, const char *&hint) {
  switch (problem) {
    case Problem::NoNetwork:
      headline = "No network: tennis news not loaded";
      hint = "Retried with the next weather update.";
      return;
    case Problem::NotFound:
      headline = "Tennis feed not found (HTTP 404)";
      hint = "Check that GitHub Pages publishes tennis.json.";
      return;
    case Problem::Unavailable:
      headline = "Tennis feed unavailable";
      hint = "Retried with the next weather update.";
      return;
    case Problem::BadData:
      headline = "Tennis feed could not be read";
      hint = "Retried with the next weather update.";
      return;
    default:
      headline = "Tennis news not loaded yet";
      hint = "It is fetched with the weather, about once an hour.";
  }
}

// Just after `"key":` where the quoted key starts outside a string value, so
// the same text inside a headline does not match; nullptr if missing.
inline const char *findValue(const char *json, const char *key) {
  if (!json || !key) return nullptr;
  const size_t length = strlen(key);
  bool inString = false;
  for (const char *at = json; *at; at++) {
    if (inString) {
      if (*at == '\\' && at[1]) at++;
      else if (*at == '"') inString = false;
      continue;
    }
    if (*at != '"') continue;
    if (!strncmp(at + 1, key, length) && at[1 + length] == '"' && at[2 + length] == ':')
      return at + 3 + length;
    inString = true;
  }
  return nullptr;
}

// Value of `"key":` as a string, unescaped; false if missing or not a string.
// Text longer than `size - 1` is cut. Raw UTF-8 bytes are preserved; Unicode
// escape sequences become '?'.
inline bool stringValue(const char *json, const char *key, char *out, size_t size) {
  const char *at = findValue(json, key);
  if (!at || !size) return false;
  while (*at == ' ') at++;
  if (*at++ != '"') return false;
  size_t n = 0;
  for (; *at && *at != '"'; at++) {
    char c = *at;
    if (c == '\\') {
      c = *++at;
      if (!c) return false;
      if (c == 'u') {
        for (int i = 0; i < 4 && at[1]; i++) at++;
        c = '?';
      } else if (c == 'n' || c == 't' || c == 'r') {
        c = ' ';
      }
    }
    if (n + 1 < size) out[n++] = c;
  }
  if (*at != '"') return false;
  out[n] = '\0';
  return true;
}

inline bool intValue(const char *json, const char *key, int64_t &value) {
  const char *at = findValue(json, key);
  if (!at) return false;
  char *end;
  const long long parsed = strtoll(at, &end, 10);
  if (end == at) return false;
  value = parsed;
  return true;
}

inline Surface surfaceOf(const char *name) {
  if (!name) return Surface::Unknown;
  if (!strncmp(name, "hard", 4)) return Surface::Hard;
  if (!strncmp(name, "clay", 4)) return Surface::Clay;
  if (!strncmp(name, "grass", 5)) return Surface::Grass;
  if (!strncmp(name, "indoor", 6)) return Surface::Indoor;
  return Surface::Unknown;
}

inline const char *surfaceName(Surface surface) {
  switch (surface) {
    case Surface::Hard: return "Hard";
    case Surface::Clay: return "Clay";
    case Surface::Grass: return "Grass";
    case Surface::Indoor: return "Indoor";
    default: return "";
  }
}

// Days since 1970-01-01 of a civil date (H. Hinnant's algorithm).
inline int32_t daysFromCivil(int year, int month, int day) {
  const int y = year - (month <= 2);
  const int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
  const int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

inline void civilFromDays(int32_t days, int &year, int &month, int &day) {
  days += 719468;
  const int era = (days >= 0 ? days : days - 146096) / 146097;
  const int doe = days - era * 146097;
  const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int mp = (5 * doy + 2) / 153;
  day = doy - (153 * mp + 2) / 5 + 1;
  month = mp < 10 ? mp + 3 : mp - 9;
  year = yoe + era * 400 + (month <= 2);
}

// "YYYY-MM-DD" as days since 1970-01-01; -1 if invalid, including dates such
// as 31 February that would roll into the next month.
inline int32_t dayNumber(const char *date) {
  int year, month, day;
  if (!date || strlen(date) != 10 || sscanf(date, "%4d-%2d-%2d", &year, &month, &day) != 3 ||
      month < 1 || month > 12 || day < 1 || day > 31)
    return -1;
  const int32_t days = daysFromCivil(year, month, day);
  int y, m, d;
  civilFromDays(days, y, m, d);
  return m == month && d == day ? days : -1;
}

// Local calendar day (days since 1970-01-01) of a Unix time; `offset` is local
// time minus UTC in minutes.
inline int32_t localDay(int64_t utc, int offset) {
  const int64_t local = utc + static_cast<int64_t>(offset) * 60;
  return static_cast<int32_t>((local >= 0 ? local : local - 86399) / 86400);
}

// Day of the year (1-based) and the year of a days-since-1970 day.
inline int dayOfYear(int32_t days, int &year) {
  int month, day;
  civilFromDays(days, year, month, day);
  return days - daysFromCivil(year, 1, 1) + 1;
}

inline bool leapYear(int year) {
  return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

// "Jan 3".
inline void dateLabel(int32_t days, char *out, size_t size) {
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  int year, month, day;
  civilFromDays(days, year, month, day);
  snprintf(out, size, "%.3s %d", months + (month - 1) * 3, day);
}

// "15:30" in local time.
inline void clockLabel(int64_t utc, int offset, char *out, size_t size) {
  const int64_t local = utc + static_cast<int64_t>(offset) * 60;
  const int minute = static_cast<int>(((local % 86400) + 86400) % 86400 / 60);
  snprintf(out, size, "%02d:%02d", minute / 60, minute % 60);
}

inline void localTimestamp(int64_t utc, int offset, char *out, size_t size) {
  int year, month, day;
  civilFromDays(localDay(utc, offset), year, month, day);
  char clock[8];
  clockLabel(utc, offset, clock, sizeof(clock));
  snprintf(out, size, "%04d-%02d-%02dT%s", year, month, day, clock);
}

inline void digestClockLabel(int64_t generated, int offset, char *out, size_t size) {
  if (generated > 0) clockLabel(generated, offset, out, size);
  else snprintf(out, size, "--:--");
}

// Detail under the start date: "in 8 days - Hard", "Tomorrow - Clay",
// "Today - Grass", or "Started" once it has begun.
inline void countdown(const EventTile &event, int64_t now, int offset, char *out,
                      size_t size) {
  const int32_t days = event.startDay - localDay(now, offset);
  const char *surface = surfaceName(event.surface);
  const char *dot = *surface ? " - " : "";
  if (days > 1) snprintf(out, size, "in %d days%s%s", static_cast<int>(days), dot, surface);
  else if (days == 1) snprintf(out, size, "Tomorrow%s%s", dot, surface);
  else if (days == 0) snprintf(out, size, "Today%s%s", dot, surface);
  else snprintf(out, size, "Started%s%s", dot, surface);
}

// When the shown data was current: the digest's own time when it is older
// than the fetch (an unchanged file kept being served), else the fetch time.
inline int64_t dataTime(int64_t fetchedAt, int64_t generated) {
  return generated > 0 && generated < fetchedAt ? generated : fetchedAt;
}

// `limit`: the age that counts as old; Schedule::staleAfter scales it with the schedule.
inline bool stale(int64_t now, int64_t fetchedAt, int64_t generated,
                  int64_t limit = STALE_AFTER_S) {
  return fetchedAt <= 0 || now - dataTime(fetchedAt, generated) > limit;
}

// "hard:1-90,clay:91-160" into segments; returns the count.
inline uint8_t parseSegments(const char *text, Segment *segments, uint8_t max) {
  uint8_t count = 0;
  while (text && *text && count < max) {
    char name[8];
    unsigned from, to;
    int used = 0;
    if (sscanf(text, "%7[a-z]:%u-%u%n", name, &from, &to, &used) != 3 || !from ||
        from > to || to > 366)
      break;
    segments[count++] = {static_cast<uint16_t>(from), static_cast<uint16_t>(to),
                         surfaceOf(name)};
    text += used;
    if (*text == ',') text++;
  }
  return count;
}

// "AO:25,RG:150" into markers; returns the count.
inline uint8_t parseMarkers(const char *text, Marker *markers, uint8_t max) {
  uint8_t count = 0;
  while (text && *text && count < max) {
    Marker marker = {};
    unsigned day;
    int used = 0;
    if (sscanf(text, "%7[A-Za-z]:%u%n", marker.label, &day, &used) != 2 || !day || day > 366)
      break;
    marker.day = static_cast<uint16_t>(day);
    markers[count++] = marker;
    text += used;
    if (*text == ',') text++;
  }
  return count;
}

// "Zverev:20,de Minaur:14" into names and numbers; returns the count. Names
// are cut to `size - 1`; an entry without a number ends the list.
template <typename Entry, typename Number>
inline uint8_t parsePairs(const char *text, Entry *entries, uint8_t max,
                          Number Entry::*number, uint32_t limit) {
  uint8_t count = 0;
  while (text && *text && count < max) {
    const char *end = strchr(text, ',');
    if (!end) end = text + strlen(text);
    const char *colon = static_cast<const char *>(memchr(text, ':', end - text));
    if (!colon || colon == text) break;
    char *after;
    const unsigned long value = strtoul(colon + 1, &after, 10);
    if (after == colon + 1 || after != end || value > limit) break;
    Entry entry = {};
    const size_t length = static_cast<size_t>(colon - text);
    snprintf(entry.name, sizeof(entry.name), "%.*s", static_cast<int>(length), text);
    entry.*number = static_cast<Number>(value);
    entries[count++] = entry;
    text = *end ? end + 1 : end;
  }
  return count;
}

// "AO:SIN,RG:ALC" onto the markers with those labels.
inline void parseWinners(const char *text, Marker *markers, uint8_t count) {
  while (text && *text) {
    char label[8] = "", tag[4] = "";
    int used = 0;
    if (sscanf(text, "%7[A-Za-z]:%3[A-Za-z]%n", label, tag, &used) != 2) break;
    for (uint8_t i = 0; i < count; i++)
      if (!strcmp(markers[i].label, label)) snprintf(markers[i].winner, 4, "%s", tag);
    text += used;
    while (*text && *text != ',') text++;
    if (*text == ',') text++;
  }
}

// Parses a version 1 digest. Missing optional fields are left empty; a
// missing version, story or tournament name rejects it.
inline bool parse(const char *json, Report &report) {
  int64_t version = 0;
  Report r = {};
  if (!intValue(json, "v", version) || version != 1 ||
      !stringValue(json, "story", r.story, sizeof(r.story)) ||
      !stringValue(json, "e_name", r.event.name, sizeof(r.event.name)))
    return false;
  int64_t number = 0;
  if (intValue(json, "generated", number)) r.generated = number;
  if (intValue(json, "year", number)) r.year = static_cast<int32_t>(number);
  EventTile &e = r.event;
  stringValue(json, "e_title", e.title, sizeof(e.title));
  stringValue(json, "e_sub", e.sub, sizeof(e.sub));
  stringValue(json, "e_round", e.round, sizeof(e.round));
  stringValue(json, "e_match", e.match, sizeof(e.match));
  stringValue(json, "e_more", e.more, sizeof(e.more));
  stringValue(json, "e_score", e.score, sizeof(e.score));
  stringValue(json, "e_champ", e.champion, sizeof(e.champion));
  stringValue(json, "e_h2h", e.h2h, sizeof(e.h2h));
  e.rain = NO_RAIN;
  if (intValue(json, "e_edge", number) && number > 0 && number <= 100)
    e.edge = static_cast<uint8_t>(number);
  if (intValue(json, "e_temp", number) && number >= -60 && number <= 60) {
    e.hasTemperature = 1;
    e.temperature = static_cast<int8_t>(number);
    if (intValue(json, "e_rain", number) && number >= 0 && number <= 100)
      e.rain = static_cast<uint8_t>(number);
  }
  if (intValue(json, "e_match_utc", number) && number > 0) e.matchUtc = number;
  int64_t left = 0, total = 0;
  if (intValue(json, "e_left", left) && intValue(json, "e_total", total) && total > 0 &&
      total <= 255 && left >= 0 && left <= total) {
    e.left = static_cast<uint8_t>(left);
    e.total = static_cast<uint8_t>(total);
  }
  char text[200];
  e.startDay = stringValue(json, "e_start", text, sizeof(text)) ? dayNumber(text) : -1;
  if (stringValue(json, "e_surface", text, sizeof(text))) e.surface = surfaceOf(text);
  InfoTile *tiles[] = {&r.pick, &r.extra};
  const char *prefixes[] = {"p", "x"};
  for (int i = 0; i < 2; i++) {
    char key[16];
    snprintf(key, sizeof(key), "%s_title", prefixes[i]);
    stringValue(json, key, tiles[i]->title, sizeof(tiles[i]->title));
    snprintf(key, sizeof(key), "%s_big", prefixes[i]);
    stringValue(json, key, tiles[i]->big, sizeof(tiles[i]->big));
    snprintf(key, sizeof(key), "%s_line", prefixes[i]);
    stringValue(json, key, tiles[i]->line, sizeof(tiles[i]->line));
    snprintf(key, sizeof(key), "%s_detail", prefixes[i]);
    stringValue(json, key, tiles[i]->detail, sizeof(tiles[i]->detail));
  }
  stringValue(json, "p_path", r.pick.foot, sizeof(r.pick.foot));
  stringValue(json, "p_model", r.pick.tail, sizeof(r.pick.tail));
  stringValue(json, "p_change", r.pickChange, sizeof(r.pickChange));
  stringValue(json, "x_score", r.extra.foot, sizeof(r.extra.foot));
  if (stringValue(json, "p_bars", text, sizeof(text)))
    r.barCount = parsePairs(text, r.bars, MAX_BARS, &Bar::percent, 100);
  if (stringValue(json, "p_draw", text, sizeof(text))) {
    r.drawCount = parsePairs(text, r.draw, MAX_DRAW, &Bar::percent, 100);
    if (r.drawCount != 2 && r.drawCount != 4 && r.drawCount != 8) r.drawCount = 0;
  }
  if (stringValue(json, "p_race", text, sizeof(text)) && intValue(json, "p_race_from", number) &&
      number >= 1 && number <= 200) {
    r.raceCount = parsePairs(text, r.race, MAX_RUNGS, &Rung::points, 100000);
    r.raceFrom = static_cast<uint8_t>(number);
  }
  if (stringValue(json, "x_ladder", text, sizeof(text)))
    r.rungCount = parsePairs(text, r.rungs, MAX_RUNGS, &Rung::points, 100000);
  if (stringValue(json, "p_trend", text, sizeof(text))) {
    const long trend = strtol(text, nullptr, 10);
    r.trend = static_cast<int8_t>(trend < -99 ? -99 : trend > 99 ? 99 : trend);
  }
  stringValue(json, "note", r.note, sizeof(r.note));
  if (stringValue(json, "segments", text, sizeof(text)))
    r.segmentCount = parseSegments(text, r.segments, MAX_SEGMENTS);
  if (stringValue(json, "markers", text, sizeof(text)))
    r.markerCount = parseMarkers(text, r.markers, MAX_MARKERS);
  // Keep the strip inside the season's days (365 outside leap years).
  const uint16_t yearDays = r.year > 0 && !leapYear(r.year) ? 365 : 366;
  uint8_t kept = 0;
  for (uint8_t i = 0; i < r.segmentCount; i++) {
    Segment s = r.segments[i];
    if (s.from > yearDays) continue;
    if (s.to > yearDays) s.to = yearDays;
    r.segments[kept++] = s;
  }
  r.segmentCount = kept;
  kept = 0;
  for (uint8_t i = 0; i < r.markerCount; i++)
    if (r.markers[i].day <= yearDays) r.markers[kept++] = r.markers[i];
  r.markerCount = kept;
  if (stringValue(json, "winners", text, sizeof(text)))
    parseWinners(text, r.markers, r.markerCount);
  r.available = 1;
  report = r;
  return true;
}

// --- Retained copy -----------------------------------------------------------

constexpr uint32_t MAGIC = 0x53505434;  // "SPT4"

struct Snapshot {
  uint32_t magic, checksum;
  Report report;
};

static_assert(sizeof(Snapshot) <= 1408, "Sport RTC cache exceeds its memory budget");

inline uint32_t checksum(const Report &report) {
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&report);
  uint32_t result = 2166136261U;
  for (size_t i = 0; i < sizeof(report); i++) {
    result ^= bytes[i];
    result *= 16777619U;
  }
  return result;
}

template <size_t N> inline bool terminated(const char (&text)[N]) {
  return memchr(text, '\0', N) != nullptr;
}

inline bool stringsValid(const Report &r) {
  const EventTile &e = r.event;
  if (!terminated(r.story) || !terminated(e.title) || !terminated(e.name) ||
      !terminated(e.sub) || !terminated(e.round) || !terminated(e.match) ||
      !terminated(e.more) || !terminated(e.score) || !terminated(e.champion) ||
      !terminated(e.h2h) || !terminated(r.pickChange) || !terminated(r.note) ||
      r.segmentCount > MAX_SEGMENTS ||
      r.markerCount > MAX_MARKERS || r.barCount > MAX_BARS || r.drawCount > MAX_DRAW ||
      r.rungCount > MAX_RUNGS || r.raceCount > MAX_RUNGS || e.left > e.total ||
      e.surface > Surface::Indoor || e.edge > 100 || (e.rain > 100 && e.rain != NO_RAIN))
    return false;
  const InfoTile *tiles[] = {&r.pick, &r.extra};
  for (const InfoTile *t : tiles)
    if (!terminated(t->title) || !terminated(t->big) || !terminated(t->line) ||
        !terminated(t->detail) || !terminated(t->foot) || !terminated(t->tail))
      return false;
  for (const Bar &b : r.bars)
    if (!terminated(b.name) || b.percent > 100) return false;
  for (const Bar &b : r.draw)
    if (!terminated(b.name) || b.percent > 100) return false;
  for (const Rung &rung : r.rungs)
    if (!terminated(rung.name)) return false;
  for (const Rung &rung : r.race)
    if (!terminated(rung.name)) return false;
  for (const Marker &m : r.markers)
    if (!terminated(m.label) || !terminated(m.winner)) return false;
  for (const Segment &s : r.segments)
    if (s.surface > Surface::Indoor) return false;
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
      !stringsValid(snapshot.report))
    return false;
  report = snapshot.report;
  return true;
}
}  // namespace Sport
