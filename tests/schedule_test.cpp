#include <cassert>
#include "../src/schedule.h"

using namespace Schedule;

int main() {
  // 2026-12-26 10:43:01 UTC.
  const int64_t t = httpDate("Sat, 26 Dec 2026 10:43:01 GMT");
  assert(t == 1798281781);
  assert(httpDate("Thu, 01 Jan 1970 00:00:00 GMT") == 0);
  assert(httpDate("Sat, 29 Feb 2028 12:00:00 GMT") == 1835438400);
  assert(httpDate("Sat, 26 Foo 2026 10:43:01 GMT") == -1);
  assert(httpDate("garbage") == -1 && httpDate(nullptr) == -1);
  assert(clockValid(t) && !clockValid(5000));

  // 10:43:01 -> 10:47:00; 10:45:30 -> 11:02 because 10:47 is under two minutes away.
  assert(secondsToNextUpdate(t, 0, nullptr, 0) == 239);
  const int64_t hour = t - t % 3600;
  assert(secondsToNextUpdate(hour + 45 * 60 + 30, 0, nullptr, 0) == 16 * 60 + 30);
  assert(secondsToNextUpdate(hour + 47 * 60, 0, nullptr, 0) == 15 * 60);
  assert(secondsToNextUpdate(hour + 59 * 60, 0, nullptr, 0) == 3 * 60);
  // A wake that did not refresh keeps an update minute less than MIN_GAP_S away.
  assert(secondsToNextUpdate(hour + 45 * 60 + 30, 0, nullptr, 0, NO_REFRESH_GAP_S) == 90);
  assert(secondsToNextUpdate(hour + 46 * 60 + 55, 0, nullptr, 0, NO_REFRESH_GAP_S) ==
         15 * 60 + 5);

  // Slow periods in local time (UTC+2 here): hourly at XX:02 overnight, half-hourly
  // at XX:02 and XX:32 midday, wrapping past midnight, the first match winning.
  const Period periods[] = {{"00:00-06:00", 3600}, {"10:00-16:00", 1800}};
  const int64_t day = t - t % 86400;  // 2026-12-26 00:00 UTC = 02:00 local.
  auto next = [&](int localHour, int localMinute) {
    return secondsToNextUpdate(day + (localHour - 2) * 3600 + localMinute * 60, 120, periods, 2);
  };
  assert(next(2, 5) == 57 * 60);      // 02:05 -> 03:02, skipping 02:17/32/47.
  assert(next(5, 30) == 32 * 60);     // 05:30 -> 06:02, the period has ended.
  assert(next(6, 3) == 14 * 60);      // 06:03 -> 06:17, normal minutes again.
  assert(next(9, 50) == 12 * 60);     // 09:50 -> 10:02.
  assert(next(10, 3) == 29 * 60);     // 10:03 -> 10:32, skipping 10:17.
  assert(next(15, 40) == 22 * 60);    // 15:40 -> 16:02.
  assert(next(23, 50) == 12 * 60);    // 23:50 -> 00:02 next day.
  const Period wrap[] = {{"22:00-06:00", 3600}, {"bad", 60}, {"07:00-07:00", 60}};
  assert(periodSeconds(23 * 60, wrap, 3) == 3600 && periodSeconds(5 * 60, wrap, 3) == 3600);
  assert(periodSeconds(7 * 60, wrap, 3) == 0 && periodSeconds(12 * 60, wrap, 3) == 0);
  int start, end;
  assert(parseRange("00:00-24:00", start, end) && start == 0 && end == 1440);
  assert(!parseRange("25:00-01:00", start, end) && !parseRange("10:00-24:30", start, end));
  const Period allDay[] = {{"00:00-24:00", 3600}};
  assert(periodSeconds(0, allDay, 1) == 3600 && periodSeconds(1439, allDay, 1) == 3600);

  // Intervals are honoured in seconds, not rounded to minutes: 90 s on a grid
  // from 10:02:00 local gives 10:03:30, 10:05:00, ...
  const Period fast[] = {{"10:00-11:00", 90}};
  const int64_t ten = day + 8 * 3600;  // 10:00 local.
  assert(secondsToNextUpdate(ten + 2 * 60, 120, fast, 1) == 90);
  assert(secondsToNextUpdate(ten + 3 * 60 + 30, 120, fast, 1) == 90);
  assert(secondsToNextUpdate(ten + 3 * 60 + 40, 120, fast, 1) == 80);
  // The grid runs from 00:02 local, so 2500 s lands on 10:27:00 and 11:08:40.
  const Period odd[] = {{"10:00-12:00", 2500}};
  assert(secondsToNextUpdate(ten + 2 * 60, 120, odd, 1) == 1500);
  assert(secondsToNextUpdate(ten + 27 * 60, 120, odd, 1) == 2500);

  // 0 seconds pauses refreshes: none from 00:00 to 06:00, then 06:02.
  const Period pause[] = {{"00:00-06:00", 0}, {"10:00-16:00", 1800}};
  auto paused = [&](int localHour, int localMinute) {
    return secondsToNextUpdate(day + (localHour - 2) * 3600 + localMinute * 60, 120, pause, 2);
  };
  assert(paused(23, 50) == 6 * 3600 + 12 * 60);  // 23:50 -> 06:02, skipping 00:02.
  assert(paused(2, 5) == 3 * 3600 + 57 * 60);    // 02:05 -> 06:02.
  assert(paused(10, 3) == 29 * 60);              // Other periods still apply.
  assert(pausedAt(day + 1 * 3600, 120, pause, 2));        // 03:00 local.
  assert(!pausedAt(day + 4 * 3600, 120, pause, 2));       // 06:00 local.
  assert(!pausedAt(day + 1 * 3600, 120, periods, 2));     // A slow period is not a pause.
  assert(periodSeconds(3 * 60, pause, 2) == 0 && periodAt(3 * 60, pause, 2) == 0);
  const Period never[] = {{"00:00-24:00", 0}};
  assert(secondsToNextUpdate(t, 120, never, 1) == 86400);
  const Period off[] = {{"00:00-00:00", 0}};
  assert(secondsToNextUpdate(t, 0, off, 1) == 239 && !pausedAt(t, 0, off, 1));

  // 1, 1, 1, 5, 5, 15, 30, then hourly for good.
  const uint32_t expected[] = {60, 60, 60, 300, 300, 900, 1800, 3600, 3600};
  for (uint8_t i = 0; i < 9; i++) assert(retrySeconds(i + 1) == expected[i]);
  assert(retrySeconds(255) == 3600 && retrySeconds(0) == 60);
  return 0;
}
