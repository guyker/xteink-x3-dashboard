#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Minutes past every hour at which the dashboard refreshes. The weather source
// updates every 15 minutes, so each refresh lands two minutes after an update.
#ifndef X3_UPDATE_MINUTES
#define X3_UPDATE_MINUTES 2, 17, 32, 47
#endif
// Minutes to wait before each retry after a failed refresh; the last value
// repeats until a refresh succeeds.
#ifndef X3_RETRY_MINUTES
#define X3_RETRY_MINUTES 1, 1, 1, 5, 5, 15, 30, 60
#endif

// Slower refresh periods in local time: {"HH:MM-HH:MM", seconds}. Inside a
// period every dashboard refreshes every `seconds` exactly, on a grid counted
// from the first update minute of each local day (with 3600, at XX:02);
// elsewhere at the update minutes. 0 seconds pauses refreshes for the period;
// the first update minute after it ends resumes them. A period may wrap past
// midnight ("22:00-06:00") and "24:00" ends at midnight. The first matching
// period wins; an empty range is ignored, so {"00:00-00:00", 0} disables them.
#ifndef X3_SLOW_PERIODS
#define X3_SLOW_PERIODS {"00:00-06:00", 3600}, {"10:00-16:00", 1800}
#endif

namespace Schedule {

struct Period {
  const char *range;
  uint32_t seconds;
};

constexpr uint8_t UPDATE_MINUTES[] = {X3_UPDATE_MINUTES};
constexpr uint16_t RETRY_MINUTES[] = {X3_RETRY_MINUTES};
constexpr size_t UPDATES = sizeof(UPDATE_MINUTES) / sizeof(UPDATE_MINUTES[0]);
constexpr size_t RETRIES = sizeof(RETRY_MINUTES) / sizeof(RETRY_MINUTES[0]);
constexpr Period PERIODS[] = {X3_SLOW_PERIODS};
constexpr size_t PERIOD_COUNT = sizeof(PERIODS) / sizeof(PERIODS[0]);
// After a refresh, an update closer than this is skipped, so waking slightly
// early (the sleep timer drifts) does not refresh twice in a row.
constexpr int64_t MIN_GAP_S = 120;
// A wake that did not refresh (Power with retained data) keeps the next update.
constexpr int64_t NO_REFRESH_GAP_S = 10;
// Unix time 2024-01-01; earlier means the clock has not been set since power-up.
constexpr int64_t CLOCK_SET_AFTER = 1704067200;

enum class Status : uint8_t { Ok, NoNetwork, NoData, WorkerUnavailable };

inline bool clockValid(int64_t epoch) { return epoch >= CLOCK_SET_AFTER; }

// "HH:MM-HH:MM" as minutes of the day (end 1440 for "24:00"); false if malformed.
inline bool parseRange(const char *range, int &start, int &end) {
  int h0, m0, h1, m1;
  if (!range || sscanf(range, "%d:%d-%d:%d", &h0, &m0, &h1, &m1) != 4) return false;
  if (h0 < 0 || h0 > 23 || h1 < 0 || h1 > 24 || m0 < 0 || m0 > 59 || m1 < 0 || m1 > 59 ||
      (h1 == 24 && m1 != 0))
    return false;
  start = h0 * 60 + m0;
  end = h1 * 60 + m1;
  return true;
}

// Index of the first period covering a local minute of the day, paused ones
// included; -1 for none.
inline int periodAt(int minute, const Period *periods, size_t count) {
  for (size_t i = 0; i < count; i++) {
    int start, end;
    if (!parseRange(periods[i].range, start, end) || start == end) continue;
    const bool inside = start < end ? minute >= start && minute < end :
                                      minute >= start || minute < end;
    if (inside) return static_cast<int>(i);
  }
  return -1;
}

// Refresh interval in seconds for a local minute of the day; 0 outside every
// period and inside a paused one.
inline uint32_t periodSeconds(int minute, const Period *periods, size_t count) {
  const int i = periodAt(minute, periods, count);
  return i < 0 ? 0 : periods[i].seconds;
}

inline int64_t floorMod(int64_t value, int64_t divisor) {
  return (value % divisor + divisor) % divisor;
}

// Whether `epoch` (Unix time) falls in a paused period; `offset` is local time
// minus UTC in minutes.
inline bool pausedAt(int64_t epoch, int offset = 0, const Period *periods = PERIODS,
                     size_t count = PERIOD_COUNT) {
  const int minute =
      static_cast<int>(floorMod(epoch + static_cast<int64_t>(offset) * 60, 86400) / 60);
  const int i = periodAt(minute, periods, count);
  return i >= 0 && periods[i].seconds == 0;
}

// Seconds from `epoch` (Unix time) to the next refresh at least `minGap` seconds
// away: an update minute, or inside a slow period a multiple of its interval
// from the first update minute. `offset` is local time minus UTC in minutes.
inline int64_t secondsToNextUpdate(int64_t epoch, int offset = 0,
                                   const Period *periods = PERIODS,
                                   size_t count = PERIOD_COUNT,
                                   int64_t minGap = MIN_GAP_S) {
  const int64_t shift = static_cast<int64_t>(offset) * 60;
  const int64_t local = epoch + shift;
  int64_t best = -1;
  // Update minutes outside every period.
  const int64_t first = (local + minGap + 59) / 60;
  for (int64_t minute = first; minute < first + 2 * 1440 && best < 0; minute++) {
    const int ofDay = static_cast<int>(floorMod(minute, 1440));
    if (periodAt(ofDay, periods, count) >= 0) continue;
    for (size_t i = 0; i < UPDATES; i++)
      if (ofDay % 60 == UPDATE_MINUTES[i]) best = minute * 60;
  }
  // Each period's own grid, in whole seconds. The early-wake margin is at most
  // half the interval, so short intervals are kept as configured.
  const int64_t today = local - floorMod(local, 86400);
  for (size_t p = 0; p < count; p++) {
    const int64_t step = periods[p].seconds;
    if (step <= 0) continue;
    const int64_t margin = minGap < step / 2 ? minGap : step / 2;
    const int64_t earliest = local + (margin > 0 ? margin : 1);
    for (int64_t day = today; day < today + 3 * 86400; day += 86400) {
      const int64_t anchor = day + UPDATE_MINUTES[0] * 60;
      const int64_t from = earliest > day ? earliest : day;
      int64_t at = anchor + ((from - anchor) / step) * step;
      while (at < from) at += step;
      for (; at < day + 86400 && (best < 0 || at < best); at += step)
        if (periodAt(static_cast<int>((at - day) / 60), periods, count) == static_cast<int>(p)) {
          best = at;
          break;
        }
    }
  }
  // Nothing in two days only when paused periods cover the whole day.
  return best < 0 ? 86400 : best - local;
}

// Delay before the next attempt after `failures` consecutive failed refreshes.
inline uint32_t retrySeconds(uint8_t failures) {
  size_t index = failures ? failures - 1 : 0;
  if (index >= RETRIES) index = RETRIES - 1;
  return RETRY_MINUTES[index] * 60u;
}

// Unix time from an HTTP Date header ("Sat, 26 Dec 2026 10:43:01 GMT"); -1 if invalid.
inline int64_t httpDate(const char *text) {
  const char *comma = text ? strchr(text, ',') : nullptr;
  if (!comma) return -1;
  int day, year, hour, minute, second;
  char name[4] = {};
  if (sscanf(comma + 1, " %d %3s %d %d:%d:%d", &day, name, &year, &hour, &minute,
             &second) != 6)
    return -1;
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char *found = strlen(name) == 3 ? strstr(months, name) : nullptr;
  if (!found || (found - months) % 3) return -1;
  const int month = static_cast<int>(found - months) / 3 + 1;
  if (year < 1970 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60) return -1;
  // Days from 1970-01-01 to the civil date (H. Hinnant's algorithm).
  const int y = year - (month <= 2);
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const int64_t days = static_cast<int64_t>(era) * 146097 + yoe * 365 + yoe / 4 - yoe / 100 +
                       doy - 719468;
  return days * 86400 + hour * 3600 + minute * 60 + second;
}

}  // namespace Schedule
