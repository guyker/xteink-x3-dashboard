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
  assert(secondsToNextUpdate(t) == 239);
  const int64_t hour = t - t % 3600;
  assert(secondsToNextUpdate(hour + 45 * 60 + 30) == 16 * 60 + 30);
  assert(secondsToNextUpdate(hour + 47 * 60) == 15 * 60);
  assert(secondsToNextUpdate(hour + 59 * 60) == 3 * 60);

  // 1, 1, 1, 5, 5, 15, 30, then hourly for good.
  const uint32_t expected[] = {60, 60, 60, 300, 300, 900, 1800, 3600, 3600};
  for (uint8_t i = 0; i < 9; i++) assert(retrySeconds(i + 1) == expected[i]);
  assert(retrySeconds(255) == 3600 && retrySeconds(0) == 60);
  return 0;
}
