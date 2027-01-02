// The curated men's WSL Championship Tour calendar and waiting-window rules.
#pragma once
#include "retained_value.h"
#include "sport.h"

namespace Wsl {
constexpr size_t MAX_STOPS = 14;
constexpr size_t NAME = 19, PLACE = 13, WAVE = 21, NOTE = 56, ALERT_TITLE = 21;

enum class BreakType : uint8_t { Unknown, Reef, Point, Beach, Pool };

struct Stop {
  uint16_t firstDay, lastDay;  // Venue-local dates as days since 1970-01-01.
  int16_t openOffset, closeOffset;  // Venue UTC offsets at each boundary, in minutes.
  uint16_t offsetChangeDay;  // First midnight using closeOffset, or 0 if absent.
  char name[NAME];

  int64_t opens() const { return firstDay * 86400LL - openOffset * 60; }
  int64_t closes() const { return (lastDay + 1) * 86400LL - closeOffset * 60; }
};

struct Report {
  int64_t generated, fetchedAt;
  Stop stops[MAX_STOPS];
  uint32_t alertExpires;  // 0 without a verified tour alert.
  uint16_t year, finalePoints;
  uint8_t available, count, counted, countries;
  uint8_t guideStop;  // One-based stop the guide describes, or 0 without one.
  // Two break codes per byte to keep the calendar within the RTC budget.
  uint8_t breakTypes[(MAX_STOPS + 1) / 2];
  // Only the featured stop's country and guide are kept across deep sleep.
  char guidePlace[PLACE], guideWave[WAVE], guideNote[NOTE];
  char alertTitle[ALERT_TITLE], alertText[NOTE];

  BreakType breakType(size_t index) const {
    return static_cast<BreakType>((breakTypes[index / 2] >> (4 * (index % 2))) & 0xf);
  }
  bool alertActive(int64_t now) const {
    return alertExpires && (now <= 0 || now < alertExpires);
  }
};

using Snapshot = RetainedValue::Snapshot<Report>;
static_assert(sizeof(Snapshot) <= 632, "WSL RTC snapshot exceeds its budget");

inline bool validLabel(const char *text, size_t size) {
  const auto *end = static_cast<const char *>(memchr(text, '\0', size));
  if (!end || end == text || *text == ' ' || end[-1] == ' ') return false;
  for (; text < end; text++)
    if (*text < ' ' || *text > '~') return false;
  return true;
}

inline bool validOffset(int64_t offset) {
  return offset >= -12 * 60 && offset <= 14 * 60;
}

inline bool validOptionalLabel(const char *text, size_t size) {
  return memchr(text, '\0', size) && (!text[0] || validLabel(text, size));
}

inline bool valid(const Report &report) {
  if (report.available != 1 || report.count == 0 || report.count > MAX_STOPS ||
      report.counted > report.count || report.countries > report.count ||
      report.guideStop > report.count || report.year < 2020 || report.year > 2099 ||
      report.generated <= 0 || report.generated > UINT32_MAX || report.fetchedAt < 0)
    return false;
  if (!validOptionalLabel(report.guidePlace, PLACE) || !validOptionalLabel(report.guideWave, WAVE) ||
      !validOptionalLabel(report.guideNote, NOTE) ||
      !validOptionalLabel(report.alertTitle, ALERT_TITLE) ||
      !validOptionalLabel(report.alertText, NOTE) ||
      !report.guideStop != !report.guidePlace[0] ||
      (!report.guideStop && (report.guideWave[0] || report.guideNote[0])) ||
      !report.alertExpires != !report.alertTitle[0] || !report.alertTitle[0] != !report.alertText[0])
    return false;
  for (size_t i = report.count; i < MAX_STOPS; i++)
    if (report.breakType(i) != BreakType::Unknown) return false;
  const int32_t first = Sport::daysFromCivil(report.year, 1, 1);
  const int32_t last = Sport::daysFromCivil(report.year + 1, 1, 1) - 1;
  int64_t previousClose = 0;
  for (uint8_t i = 0; i < report.count; i++) {
    const Stop &stop = report.stops[i];
    if (report.breakType(i) > BreakType::Pool || !validLabel(stop.name, sizeof(stop.name)) ||
        stop.firstDay < first || stop.lastDay > last || stop.firstDay > stop.lastDay ||
        !validOffset(stop.openOffset) || !validOffset(stop.closeOffset) ||
        (stop.offsetChangeDay && (stop.openOffset == stop.closeOffset ||
         stop.offsetChangeDay <= stop.firstDay || stop.offsetChangeDay > stop.lastDay + 1)) ||
        stop.opens() < previousClose || stop.closes() <= stop.opens())
      return false;
    previousClose = stop.closes();
  }
  return true;
}

template <typename T>
inline bool number(const char *json, const char *key, T &out, int64_t maximum,
                   bool optional = false) {
  const char *at = Sport::findValue(json, key);
  if (!at) return optional;
  at += strspn(at, " \t\r\n");
  if (*at < '0' || *at > '9') return false;
  char *end;
  const long long value = strtoll(at, &end, 10);
  end += strspn(end, " \t\r\n");
  if ((*end != ',' && *end != '}') || value <= 0 || value > maximum) return false;
  out = static_cast<T>(value);
  return true;
}

template <size_t N>
inline bool readLabel(const char *json, const char *key, char (&out)[N], bool optional = false) {
  if (optional && !Sport::findValue(json, key)) return true;
  char text[N + 1];
  if (!Sport::stringValue(json, key, text, sizeof(text)) || !validLabel(text, N)) return false;
  strcpy(out, text);
  return true;
}

inline bool readOffset(const char *json, const char *key, int32_t day, int16_t &out) {
  uint32_t instant;
  if (!number(json, key, instant, UINT32_MAX)) return false;
  const int64_t delta = day * 86400LL - instant;
  if (delta % 60 != 0 || !validOffset(delta / 60)) return false;
  out = static_cast<int16_t>(delta / 60);
  return true;
}

inline bool parse(const char *json, Report &report) {
  if (!json) return false;
  json += strspn(json, " \t\r\n");
  if (*json != '{') return false;
  const char *end = json + strlen(json);
  while (end > json && strchr(" \t\r\n", end[-1])) end--;
  if (end[-1] != '}') return false;
  Report parsed = {};
  uint8_t version;
  if (!number(json, "v", version, 1) ||
      !number(json, "generated", parsed.generated, UINT32_MAX) ||
      !number(json, "year", parsed.year, 2099) ||
      !number(json, "count", parsed.count, MAX_STOPS) ||
      !number(json, "counted", parsed.counted, parsed.count, true) ||
      !number(json, "finale", parsed.finalePoints, UINT16_MAX, true) ||
      !number(json, "countries", parsed.countries, parsed.count, true) ||
      !number(json, "g", parsed.guideStop, parsed.count, true) ||
      !readLabel(json, "gw", parsed.guideWave, true) ||
      !readLabel(json, "gn", parsed.guideNote, true) ||
      !number(json, "ax", parsed.alertExpires, UINT32_MAX, true) ||
      !readLabel(json, "at", parsed.alertTitle, true) ||
      !readLabel(json, "al", parsed.alertText, true))
    return false;
  for (uint8_t i = 0; i < parsed.count; i++) {
    Stop &stop = parsed.stops[i];
    char key[8];
    const int len = snprintf(key, sizeof(key), "s%u", i + 1U);
    if (!readLabel(json, key, stop.name)) return false;
    key[len + 1] = '\0';
    key[len] = 'p';
    char place[PLACE] = {};
    if (!readLabel(json, key, place)) return false;
    if (i + 1U == parsed.guideStop) memcpy(parsed.guidePlace, place, PLACE);
    key[len] = 'd';
    if (!number(json, key, stop.firstDay, UINT16_MAX)) return false;
    key[len] = 'e';
    if (!number(json, key, stop.lastDay, UINT16_MAX)) return false;
    key[len] = 'a';
    if (!readOffset(json, key, stop.firstDay, stop.openOffset)) return false;
    key[len] = 'b';
    if (!readOffset(json, key, stop.lastDay + 1, stop.closeOffset)) return false;
    key[len] = 't';
    if (!number(json, key, stop.offsetChangeDay, UINT16_MAX, true)) return false;
    key[len] = 'k';
    uint8_t kind = 0;
    if (!number(json, key, kind, static_cast<uint8_t>(BreakType::Pool), true)) return false;
    parsed.breakTypes[i / 2] |= kind << (4 * (i % 2));
  }
  parsed.available = 1;
  if (!valid(parsed)) return false;
  report = parsed;
  return true;
}

enum class Phase : uint8_t { Unknown, Upcoming, Open, Ended };
struct Position {
  Phase phase;
  uint8_t index;  // Current or next stop; count after the last window closes.
};

inline Position position(const Report &report, int64_t now) {
  if (now <= 0) return {Phase::Unknown, 0};
  for (uint8_t i = 0; i < report.count; i++) {
    const Stop &stop = report.stops[i];
    if (now < stop.opens()) return {Phase::Upcoming, i};
    if (now < stop.closes()) return {Phase::Open, i};
  }
  return {Phase::Ended, report.count};
}

inline int windowDays(const Stop &stop) {
  return stop.lastDay - stop.firstDay + 1;
}

// Most whole venue-local days with no waiting window between two stops.
inline int longestGap(const Report &report) {
  int gap = 0;
  for (uint8_t i = 1; i < report.count; i++) {
    const int days = report.stops[i].firstDay - report.stops[i - 1].lastDay - 1;
    if (days > gap) gap = days;
  }
  return gap;
}

// Venue-local days before the window opens, or 0 once it has opened.
inline int daysUntil(const Stop &stop, int64_t now) {
  if (now >= stop.opens()) return 0;
  return stop.firstDay - Sport::localDay(now, stop.openOffset);
}

// One-based venue day, or 0 outside the window or when an older digest lacks
// the change date. Use midnight, not elapsed 24-hour stretches.
inline int windowDay(const Stop &stop, int64_t now) {
  if (now < stop.opens() || now >= stop.closes()) return 0;
  if (stop.openOffset == stop.closeOffset)
    return Sport::localDay(now, stop.openOffset) - stop.firstDay + 1;
  if (!stop.offsetChangeDay) return 0;
  const int32_t newDay = Sport::localDay(now, stop.closeOffset);
  if (newDay >= stop.offsetChangeDay) return newDay - stop.firstDay + 1;
  const int32_t oldDay = Sport::localDay(now, stop.openOffset);
  // After a rollback the old offset can reach the next date an hour early.
  return (oldDay < stop.offsetChangeDay ? oldDay : stop.offsetChangeDay - 1) - stop.firstDay + 1;
}
}  // namespace Wsl
