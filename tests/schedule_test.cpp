#include <cassert>
#include "../src/schedule.h"

using namespace Schedule;

int main() {
  // 2026-12-26 10:43:01 UTC, a Saturday.
  const int64_t t = httpDate("Sat, 26 Dec 2026 10:43:01 GMT");
  assert(t == 1798281781);
  assert(httpDate("Thu, 01 Jan 1970 00:00:00 GMT") == 0);
  assert(httpDate("Sat, 29 Feb 2028 12:00:00 GMT") == 1835438400);
  assert(httpDate("Sat, 26 Foo 2026 10:43:01 GMT") == -1);
  assert(httpDate("garbage") == -1 && httpDate(nullptr) == -1);
  assert(clockValid(t) && !clockValid(5000));

  // Spring skips the nonexistent local hour; autumn has two real occurrences.
  const int64_t spring = httpDate("Sun, 28 Mar 2027 01:00:00 GMT");
  const int64_t autumn = httpDate("Sun, 31 Oct 2027 01:00:00 GMT");
  const ProfileClock::Transition transitions[] = {{t, 0}, {spring, 60}, {autumn, 0}};
  const ProfileClock::Zone london{transitions, 3, autumn + 86400};
  const FeedPlan hourlyFeeds[FEEDS] = {{60, 0, 0}, {60, 0, 0}, {60, 0, 0},
      {60, 0, 0}, {60, 0, 0}, {60, 0, 0}, {60, 0, 0}, {60, 0, 0}};
  const Plan hourly = {2, nullptr, 0, hourlyFeeds, nullptr, 0};
  assert(nextSlot(Feed::Weather, spring - 1, london, hourly) == spring + 120);
  assert(localMinute(spring + 120, london.offset(spring + 120)) % 1440 == 122);
  const int64_t repeated1 = autumn - 3600 + 120, repeated2 = autumn + 120;
  assert(nextSlot(Feed::Weather, repeated1 + 1, london, hourly) == repeated2);
  assert(feedDue(Feed::Weather, repeated2, repeated1, london, hourly));
  assert(localMinute(repeated1, london.offset(repeated1)) ==
         localMinute(repeated2, london.offset(repeated2)));
  assert(london.utcMinute(localMinute(repeated1, 60), repeated2) == repeated2 / 60);
  assert(london.covered(spring) && !london.covered(autumn + 86400));
  assert(nextWake(spring, 345, hourly) == spring + 17 * 60);  // Kathmandu UTC+5:45.

  // Local time is UTC+2 below; `at` turns a local day and time into Unix time.
  constexpr int offset = 120;
  const int64_t midnight = t - t % 86400 - offset * 60;  // Saturday 00:00 local.
  auto at = [&](int day, int hour, int minute) {
    return midnight + day * 86400LL + hour * 3600 + minute * 60;
  };
  constexpr uint8_t ALL = 0x7F, SAT = 1 << 6;
  using F = Feed;

  // The defaults: weather every 15 min, hourly overnight, half-hourly at midday;
  // digests hourly or two-hourly on the same XX:02 grid.
  const Window defaults[] = {{0, 360, ALL, 60}, {600, 960, ALL, 30}};
  const FeedPlan feeds[] = {{15, 0, 0}, {60, 0, 0}, {60, 0, 0}, {60, 0, 0},
                            {60, 0, 0}, {120, 0, 0}, {120, 0, 0}};
  const Plan plan = {2, defaults, 2, feeds, nullptr, 0};
  auto wake = [&](const Plan &p, int64_t from) { return nextWake(from, offset, p); };
  assert(wake(plan, at(0, 10, 43) + MIN_GAP_S) == at(0, 11, 2));  // Half-hourly at midday.
  assert(wake(plan, at(0, 16, 3)) == at(0, 16, 17));              // 15 min again after 16:00.
  assert(wake(plan, at(0, 2, 5)) == at(0, 3, 2));                 // Hourly overnight.
  assert(wake(plan, at(0, 23, 50)) == at(1, 0, 2));               // Across midnight.
  assert(nextSlot(F::Markets, at(0, 11, 3), offset, plan) == at(0, 12, 2));
  assert(nextSlot(F::Sport, at(0, 11, 3), offset, plan) == at(0, 12, 2));
  int wakesPerDay = 0;
  for (int64_t time = wake(plan, at(0, 0, 0)); time < at(1, 0, 0); time = wake(plan, time + 1))
    wakesPerDay++;
  assert(wakesPerDay == 66);  // As tools/wake_schedule.py reports for the defaults.

  // A slower global period overrides every dashboard and syncs them to its grid;
  // overlapping the 00:00-06:00 hourly one, the slowest wins.
  const Window sleepy[] = {{0, 360, ALL, 60}, {180, 510, ALL, 120}, {600, 960, ALL, 30}};
  const Plan slow = {2, sleepy, 3, feeds, nullptr, 0};
  assert(wake(slow, at(0, 2, 3)) == at(0, 4, 2));  // Not 03:02: two-hourly from 03:00.
  assert(wake(slow, at(0, 4, 3)) == at(0, 6, 2));
  assert(nextSlot(F::Weather, at(0, 4, 3), offset, slow) == at(0, 6, 2));
  assert(nextSlot(F::Sport, at(0, 4, 3), offset, slow) == at(0, 6, 2));
  assert(wake(slow, at(0, 8, 3)) == at(0, 8, 32));  // The own 15 min grid after 08:30.
  assert(effectiveMinutes(F::Tech, localMinute(at(0, 5, 0), offset), slow) == 120);
  assert(effectiveMinutes(F::Tech, localMinute(at(0, 12, 0), offset), slow) == 120);
  assert(effectiveMinutes(F::Weather, localMinute(at(0, 12, 0), offset), slow) == 30);

  // Quiet periods win over every interval, then the first slot after them resumes.
  const Window quiet[] = {{1380, 360, ALL, 0}, {0, 1440, ALL, 60}};
  const Plan night = {2, quiet, 2, feeds, nullptr, 0};
  assert(wake(night, at(0, 21, 50)) == at(0, 22, 2) && wake(night, at(0, 22, 3)) == at(1, 6, 2));
  assert(quietAt(at(1, 3, 0), offset, night) && !quietAt(at(1, 6, 0), offset, night));

  // Weekday rules: a wrapping Saturday-night period covers Sunday morning only.
  const Window saturday[] = {{1320, 480, SAT, 0}};
  const Plan weekend = {2, saturday, 1, feeds, nullptr, 0};
  assert(quietAt(at(0, 23, 0), offset, weekend) && quietAt(at(1, 7, 0), offset, weekend));
  assert(!quietAt(at(1, 23, 0), offset, weekend) && !quietAt(at(2, 7, 0), offset, weekend));
  assert(!quietAt(at(0, 7, 0), offset, weekend));
  assert(wake(weekend, at(0, 21, 50)) == at(1, 8, 2));

  // Active hours: Markets only 07:00-23:00, so its first slot is 08:02.
  const Window hours[] = {{420, 1380, ALL, 0}};
  FeedPlan limited[FEEDS];
  for (size_t i = 0; i < FEEDS; i++) limited[i] = feeds[i];
  limited[static_cast<size_t>(F::Markets)] = {120, 0, 1};
  const Plan markets = {2, defaults, 2, limited, hours, 1};
  assert(nextSlot(F::Markets, at(0, 22, 3), offset, markets) == at(1, 8, 2));
  assert(!feedActive(F::Markets, localMinute(at(0, 23, 0), offset), markets));
  assert(feedActive(F::Sport, localMinute(at(0, 23, 0), offset), markets));

  // A dashboard faster than weather wakes the device on its own.
  FeedPlan fast[FEEDS];
  for (size_t i = 0; i < FEEDS; i++) fast[i] = {120, 0, 0};
  fast[static_cast<size_t>(F::Tech)] = {30, 0, 0};
  const Plan techFirst = {2, nullptr, 0, fast, nullptr, 0};
  assert(wake(techFirst, at(0, 12, 3)) == at(0, 12, 32));
  assert(nextSlot(F::Weather, at(0, 12, 3), offset, techFirst) == at(0, 14, 2));

  // Due: a slot since the last fetch, counting a wake up to MIN_GAP_S early.
  const int64_t fetched = at(0, 11, 2) + 40;
  assert(!feedDue(F::Sport, at(0, 11, 32), fetched, offset, plan));
  assert(feedDue(F::Sport, at(0, 12, 1), fetched, offset, plan));  // One minute early.
  assert(!feedDue(F::Sport, at(0, 11, 59), fetched, offset, plan)); // Three minutes early.
  assert(feedDue(F::Weather, at(0, 11, 32), fetched, offset, plan));
  assert(feedDue(F::Sport, at(0, 11, 5), 0, offset, plan));          // Never fetched.
  assert(feedDue(F::Sport, fetched - 10, fetched, offset, plan));    // Clock went back.

  // Old data: 3 h normally; twice the wait for the next slot when longer.
  assert(staleAfter(F::Sport, fetched, offset, plan) == STALE_AFTER_S);
  assert(staleAfter(F::Sport, at(0, 22, 2), offset, night) == 2 * (at(1, 6, 2) - at(0, 22, 2)));
  assert(!quietAt(at(0, 22, 2), offset, night) && quietAt(at(0, 23, 2), offset, night));
  assert(staleAfter(F::Sport, 0, offset, plan) == STALE_AFTER_S);

  // Steady skip: only a weather-only slot can go, and only one.
  assert(weatherOnlyAt(at(0, 16, 17), offset, plan));
  assert(!weatherOnlyAt(at(0, 17, 2), offset, plan) && !weatherOnlyAt(at(0, 16, 20), offset, plan));
  const WakeSlots slots = wakeSlots(at(0, 16, 2), offset, plan);
  assert(slots.next == at(0, 16, 17) && slots.following == at(0, 16, 32));
  assert(canSkipSlot(at(0, 16, 2), slots, offset, 3600));
  assert(!canSkipSlot(at(0, 16, 2), slots, offset, 1799));
  assert(!canSkipSlot(5000, {5300, 5600}, offset, 3600));
  assert(!canSkipSlot(at(0, 23, 40), {at(0, 23, 47), at(1, 0, 2)}, offset, 3600));
  assert(!canSkipSlot(at(0, 16, 2), {slots.next, slots.next}, offset, 3600));
  assert(keepPlannedWake(at(0, 16, 2), slots.following) ==
         (STEADY_SKIP && MAX_STEADY_SLEEP_S >= 1800));
  assert(!keepPlannedWake(slots.following + 5, slots.following));
  assert(!keepPlannedWake(at(0, 16, 2), 0));

  // 1, 1, 1, 5, 5, 15, 30, then hourly for good.
  const uint16_t retries[] = {1, 1, 1, 5, 5, 15, 30, 60};
  const uint32_t expected[] = {60, 60, 60, 300, 300, 900, 1800, 3600, 3600};
  auto retry = [&](uint8_t failures) { return retrySeconds(failures, retries, 8); };
  for (uint8_t i = 0; i < 9; i++) assert(retry(i + 1) == expected[i]);
  assert(retry(255) == 3600 && retry(0) == 60);
  return 0;
}
