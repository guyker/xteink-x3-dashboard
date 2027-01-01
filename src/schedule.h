#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "profile_clock.h"

// Wake scheduling. Every dashboard has its own interval and optional active
// hours, on one grid: slots at anchor + k * interval minutes from each local
// midnight, so dashboards share wakes. Global periods override all of them:
// inside one, a dashboard refreshes no faster than the period's interval, on
// that period's grid; interval 0 is quiet (no timed wakes and no retries).
// Overlapping periods: quiet wins, else the slowest. Values come from
// wake_schedule.json through tools/wake_schedule.py, which mirrors these rules.
namespace Schedule {

enum class Feed : uint8_t { Weather, Sport, Surf, Trends, Prediction, Markets, Tech, Wsl };
constexpr size_t FEEDS = 8;

// A local time window. One with end < start wraps past midnight and belongs
// to the day it starts on.
struct Window {
  uint16_t start, end;  // Minutes of the day; end 1440 is midnight.
  uint8_t days;         // Bit 0 = Sunday ... bit 6 = Saturday.
  uint16_t minutes;     // Global periods: the interval, 0 = quiet.
};

struct FeedPlan {
  uint16_t minutes;                  // Own interval.
  uint8_t firstActive, activeCount;  // Its active hours in Plan::active; none = always.
};

struct Plan {
  uint16_t anchor;
  const Window *global;
  size_t globalCount;
  const FeedPlan *feeds;  // FEEDS entries, in Feed order.
  const Window *active;
  size_t activeCount;
};

}  // namespace Schedule

#ifdef X3_BUILD_PROFILE
#include "device_wake_schedule_generated.h"
#else
#include "wake_schedule_generated.h"
#endif

namespace Schedule {
constexpr size_t RETRIES = sizeof(RETRY_MINUTES) / sizeof(RETRY_MINUTES[0]);
// After a refresh, a slot closer than this is skipped, and a wake this early
// (the sleep timer drifts) still counts as the slot's.
constexpr int64_t MIN_GAP_S = 120;
// A wake that did not refresh (Power with retained data) keeps the next slot.
constexpr int64_t NO_REFRESH_GAP_S = 10;
// Unix time 2024-01-01; earlier means the clock has not been set since power-up.
constexpr int64_t CLOCK_SET_AFTER = 1704067200;
// Shown data is old after this, or after twice the wait for its next slot when longer.
constexpr int64_t STALE_AFTER_S = 3 * 3600;
// Weekday rules can put the next slot up to a week away.
constexpr int64_t SEARCH_MINUTES = 8 * 1440;

enum class Status : uint8_t { Ok, NoNetwork, NoData, WorkerUnavailable };

inline bool clockValid(int64_t epoch) { return epoch >= CLOCK_SET_AFTER; }

inline int64_t floorMod(int64_t value, int64_t divisor) {
  return (value % divisor + divisor) % divisor;
}

inline int64_t floorDiv(int64_t value, int64_t divisor) {
  return (value - floorMod(value, divisor)) / divisor;
}

// Local minutes since 1970 for Unix time `epoch`; `offset` is local time minus UTC in minutes.
inline int64_t localMinute(int64_t epoch, int offset) {
  return floorDiv(epoch + static_cast<int64_t>(offset) * 60, 60);
}

inline bool inWindow(const Window &w, int64_t minute) {
  const int64_t day = floorDiv(minute, 1440);
  const int64_t ofDay = minute - day * 1440;
  const int weekday = static_cast<int>(floorMod(day + 4, 7));  // 1970-01-01 was a Thursday.
  const bool today = w.days >> weekday & 1, yesterday = w.days >> (weekday + 6) % 7 & 1;
  if (w.start < w.end) return today && ofDay >= w.start && ofDay < w.end;
  return (today && ofDay >= w.start) || (yesterday && ofDay < w.end);
}

// The interval global periods impose at a local minute: -1 none, 0 quiet, else the slowest.
inline int32_t globalMinutes(int64_t minute, const Plan &plan = PLAN) {
  int32_t result = -1;
  for (size_t i = 0; i < plan.globalCount; i++) {
    const Window &w = plan.global[i];
    if (!inWindow(w, minute)) continue;
    if (w.minutes == 0) return 0;
    if (w.minutes > result) result = w.minutes;
  }
  return result;
}

inline bool feedActive(Feed feed, int64_t minute, const Plan &plan = PLAN) {
  const FeedPlan &f = plan.feeds[static_cast<size_t>(feed)];
  for (uint8_t i = 0; i < f.activeCount; i++)
    if (inWindow(plan.active[f.firstActive + i], minute)) return true;
  return f.activeCount == 0;
}

// The feed's interval at a local minute; 0 when quiet or outside its active hours.
inline int32_t effectiveMinutes(Feed feed, int64_t minute, const Plan &plan = PLAN) {
  const int32_t imposed = globalMinutes(minute, plan);
  if (imposed == 0 || !feedActive(feed, minute, plan)) return 0;
  const int32_t own = plan.feeds[static_cast<size_t>(feed)].minutes;
  return own > imposed ? own : imposed;
}

inline bool slotAt(Feed feed, int64_t minute, const Plan &plan = PLAN) {
  const int64_t ofDay = floorMod(minute, 1440);
  if (ofDay < plan.anchor) return false;
  const int32_t step = effectiveMinutes(feed, minute, plan);
  return step > 0 && (ofDay - plan.anchor) % step == 0;
}

// Unix time of the feed's first slot at or after `epoch`; -1 if none within a week.
inline int64_t nextSlot(Feed feed, int64_t epoch, ProfileClock::Zone zone,
                        const Plan &plan = PLAN) {
  const int64_t first = floorDiv(epoch + 59, 60) * 60;
  const int64_t limit = first + SEARCH_MINUTES * 60;
  for (int64_t at = first; at < limit;) {
    const int64_t end = zone.nextChange(at, limit);
    int64_t minute = localMinute(at, zone.offset(at));
    for (; at < end; at += 60, ++minute)
      if (slotAt(feed, minute, plan)) return at;
  }
  return -1;
}

// Unix time of the first slot of any feed at or after `epoch`; a day later if none.
inline int64_t nextWake(int64_t epoch, ProfileClock::Zone zone, const Plan &plan = PLAN) {
  int64_t best = -1;
  for (size_t i = 0; i < FEEDS; i++) {
    const int64_t at = nextSlot(static_cast<Feed>(i), epoch, zone, plan);
    if (at >= 0 && (best < 0 || at < best)) best = at;
  }
  return best >= 0 ? best : epoch + 86400;
}

inline bool quietAt(int64_t epoch, ProfileClock::Zone zone, const Plan &plan = PLAN) {
  return globalMinutes(localMinute(epoch, zone.offset(epoch)), plan) == 0;
}

// Whether the feed, last fetched at `fetchedAt`, has had a slot since. A wake up
// to MIN_GAP_S early counts as the slot's; without a sane clock it is always due.
inline bool feedDue(Feed feed, int64_t now, int64_t fetchedAt, ProfileClock::Zone zone,
                    const Plan &plan = PLAN) {
  if (!clockValid(now) || !clockValid(fetchedAt) || fetchedAt > now) return true;
  const int64_t slot = nextSlot(feed, fetchedAt + MIN_GAP_S, zone, plan);
  return slot >= 0 && slot < now + MIN_GAP_S;
}

// Age after which the feed's data is marked old: STALE_AFTER_S, or twice the wait
// from its fetch to its next slot, so quiet periods and slow intervals don't
// flag data that is as fresh as the schedule allows.
inline int64_t staleAfter(Feed feed, int64_t fetchedAt, ProfileClock::Zone zone,
                          const Plan &plan = PLAN) {
  if (!clockValid(fetchedAt)) return STALE_AFTER_S;
  const int64_t next = nextSlot(feed, fetchedAt + MIN_GAP_S, zone, plan);
  const int64_t wait = next < 0 ? SEARCH_MINUTES * 60 : next - fetchedAt;
  return 2 * wait > STALE_AFTER_S ? 2 * wait : STALE_AFTER_S;
}

// Delay before the next attempt after `failures` consecutive failed refreshes.
inline uint32_t retrySeconds(uint8_t failures, const uint16_t *delays = RETRY_MINUTES,
                             size_t count = RETRIES) {
  size_t index = failures ? failures - 1 : 0;
  if (index >= count) index = count - 1;
  return delays[index] * 60u;
}

struct WakeSlots {
  int64_t next = 0;
  int64_t following = 0;
};

// The next timer wake after a refresh, and the one after it.
inline WakeSlots wakeSlots(int64_t now, ProfileClock::Zone zone, const Plan &plan = PLAN) {
  if (!clockValid(now)) return {};
  const int64_t next = nextWake(now + MIN_GAP_S, zone, plan);
  return {next, nextWake(next + 1, zone, plan)};
}

// Whether the wake at `at` refreshes only the weather, so skipping it loses no digest.
inline bool weatherOnlyAt(int64_t at, int offset, const Plan &plan = PLAN) {
  const int64_t minute = localMinute(at, offset);
  if (!slotAt(Feed::Weather, minute, plan)) return false;
  for (size_t i = 1; i < FEEDS; i++)
    if (slotAt(static_cast<Feed>(i), minute, plan)) return false;
  return true;
}

inline bool canSkipSlot(int64_t now, WakeSlots slots, int offset, int64_t maxSleep) {
  if (!clockValid(now) || slots.next - now < MIN_GAP_S ||
      slots.following - slots.next < MIN_GAP_S || slots.following - now > maxSleep) return false;
  return floorDiv(localMinute(now, offset), 1440) ==
         floorDiv(localMinute(slots.following, offset), 1440);
}

inline bool keepPlannedWake(int64_t now, int64_t wakeAt) {
  return STEADY_SKIP && clockValid(now) && wakeAt > now && wakeAt - now <= MAX_STEADY_SLEEP_S;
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
