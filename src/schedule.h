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

namespace Schedule {

constexpr uint8_t UPDATE_MINUTES[] = {X3_UPDATE_MINUTES};
constexpr uint16_t RETRY_MINUTES[] = {X3_RETRY_MINUTES};
constexpr size_t UPDATES = sizeof(UPDATE_MINUTES) / sizeof(UPDATE_MINUTES[0]);
constexpr size_t RETRIES = sizeof(RETRY_MINUTES) / sizeof(RETRY_MINUTES[0]);
// An update closer than this is skipped, so waking slightly early (the sleep
// timer drifts) does not refresh twice in a row.
constexpr int64_t MIN_GAP_S = 120;
// Unix time 2024-01-01; earlier means the clock has not been set since power-up.
constexpr int64_t CLOCK_SET_AFTER = 1704067200;

enum class Status : uint8_t { Ok, NoNetwork, NoData };

inline bool clockValid(int64_t epoch) { return epoch >= CLOCK_SET_AFTER; }

// Seconds from `epoch` (Unix time) to the next update minute at least MIN_GAP_S
// away. Whole-hour time zones share the minute past the hour with UTC.
inline int64_t secondsToNextUpdate(int64_t epoch) {
  const int64_t hour = epoch - epoch % 3600;
  int64_t best = -1;
  for (int64_t h = 0; h < 3; h++)
    for (size_t i = 0; i < UPDATES; i++) {
      const int64_t at = hour + h * 3600 + UPDATE_MINUTES[i] * 60;
      if (at - epoch >= MIN_GAP_S && (best < 0 || at < best)) best = at;
    }
  return best - epoch;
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
