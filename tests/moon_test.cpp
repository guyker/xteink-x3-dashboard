#include <cassert>
#include "../src/data_parse.h"
#include "../src/moon.h"

static Moon::Phase utc(const char *time) { return Moon::at(DataParse::minuteOf(time)); }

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
  return 0;
}
