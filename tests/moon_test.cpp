#include <cassert>
#include <cstdlib>
#include "../src/data_parse.h"
#include "../src/moon.h"

static Moon::Phase utc(const char *time) { return Moon::at(DataParse::minuteOf(time)); }

// Moonrise/moonset in Kfar Saba (UTC), reference values from PyEphem.
static void crossing(const char *from, const char *to, const char *expected, bool rise) {
  Moon::Crossing found[4];
  const uint8_t count = Moon::crossings(DataParse::minuteOf(from), DataParse::minuteOf(to),
                                        32.175, 34.907, found, 4);
  assert(count == 1 && found[0].rise == rise);
  assert(std::llabs(found[0].minute - DataParse::minuteOf(expected)) <= 4);
}

int main() {
  // Published 2024 lunar phases (UTC).
  assert(utc("2024-01-11T11:57").illuminated < 0.01f);
  assert(utc("2024-01-25T17:54").illuminated > 0.99f);
  const auto firstQuarter = utc("2024-01-18T03:53");
  assert(firstQuarter.waxing && firstQuarter.illuminated > 0.47f && firstQuarter.illuminated < 0.53f);
  const auto lastQuarter = utc("2024-02-02T23:18");
  assert(!lastQuarter.waxing && lastQuarter.illuminated > 0.47f && lastQuarter.illuminated < 0.53f);
  assert(utc("2024-01-14T12:00").waxing && !utc("2024-01-28T12:00").waxing);
  assert(!Moon::at(-1).valid);
  crossing("2026-12-26T12:00", "2026-12-26T23:00", "2026-12-26T17:35", true);
  crossing("2026-12-26T00:00", "2026-12-26T12:00", "2026-12-26T06:49", false);
  crossing("2026-07-01T00:00", "2026-07-01T12:00", "2026-07-01T03:33", false);
  crossing("2026-07-01T12:00", "2026-07-01T23:59", "2026-07-01T18:11", true);
  crossing("2027-03-15T00:00", "2027-03-15T16:00", "2027-03-15T08:08", true);
  crossing("2027-03-15T16:00", "2027-03-15T23:59", "2027-03-15T23:18", false);
  crossing("2026-01-03T00:00", "2026-01-03T10:00", "2026-01-03T04:49", false);
  crossing("2026-01-03T10:00", "2026-01-03T20:00", "2026-01-03T14:46", true);
  Moon::Crossing day[4];
  assert(Moon::crossings(DataParse::minuteOf("2026-12-26T00:00"),
                         DataParse::minuteOf("2026-12-27T00:00"), 32.175, 34.907, day, 4) == 2);
  assert(!day[0].rise && day[1].rise);
  assert(Moon::crossings(100, 50, 32.175, 34.907, day, 4) == 0);
  return 0;
}
