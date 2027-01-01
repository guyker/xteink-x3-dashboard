// The curated men's WSL Championship Tour calendar and waiting-window rules.
#pragma once
#include "retained_value.h"
#include "sport.h"

namespace Wsl {
constexpr size_t MAX_STOPS = 14;
constexpr size_t NAME = 19, PLACE = 13;

struct Stop {
  uint16_t firstDay, lastDay;  // Venue-local dates as days since 1970-01-01.
  int16_t openOffset, closeOffset;  // Venue UTC offsets at each boundary, in minutes.
  char name[NAME], place[PLACE];

  int64_t opens() const { return firstDay * 86400LL - openOffset * 60; }
  int64_t closes() const { return (lastDay + 1) * 86400LL - closeOffset * 60; }
};

struct Report {
  int64_t generated, fetchedAt;
  Stop stops[MAX_STOPS];
  uint16_t year, finalePoints;
  uint8_t available, count, counted;
};

using Snapshot = RetainedValue::Snapshot<Report>;
static_assert(sizeof(Snapshot) <= 592, "WSL RTC snapshot exceeds its budget");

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

inline bool valid(const Report &report) {
  if (report.available != 1 || report.count == 0 || report.count > MAX_STOPS ||
      report.counted > report.count || report.year < 2020 || report.year > 2099 ||
      report.generated <= 0 || report.generated > UINT32_MAX || report.fetchedAt < 0)
    return false;
  const int32_t first = Sport::daysFromCivil(report.year, 1, 1);
  const int32_t last = Sport::daysFromCivil(report.year + 1, 1, 1) - 1;
  int64_t previousClose = 0;
  for (uint8_t i = 0; i < report.count; i++) {
    const Stop &stop = report.stops[i];
    if (!validLabel(stop.name, sizeof(stop.name)) || !validLabel(stop.place, sizeof(stop.place)) ||
        stop.firstDay < first || stop.lastDay > last || stop.firstDay > stop.lastDay ||
        !validOffset(stop.openOffset) || !validOffset(stop.closeOffset) ||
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
inline bool readLabel(const char *json, const char *key, char (&out)[N]) {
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
      !number(json, "finale", parsed.finalePoints, UINT16_MAX, true))
    return false;
  for (uint8_t i = 0; i < parsed.count; i++) {
    Stop &stop = parsed.stops[i];
    char key[8];
    const int len = snprintf(key, sizeof(key), "s%u", i + 1U);
    if (!readLabel(json, key, stop.name)) return false;
    key[len + 1] = '\0';
    key[len] = 'p';
    if (!readLabel(json, key, stop.place)) return false;
    key[len] = 'd';
    if (!number(json, key, stop.firstDay, UINT16_MAX)) return false;
    key[len] = 'e';
    if (!number(json, key, stop.lastDay, UINT16_MAX)) return false;
    key[len] = 'a';
    if (!readOffset(json, key, stop.firstDay, stop.openOffset)) return false;
    key[len] = 'b';
    if (!readOffset(json, key, stop.lastDay + 1, stop.closeOffset)) return false;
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
}  // namespace Wsl
