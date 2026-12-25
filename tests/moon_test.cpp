#include <cassert>
#include <string>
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

  auto named = [](const char *time) { return std::string(Moon::name(utc(time))); };
  assert(named("2024-01-11T11:57") == "New moon");
  assert(named("2024-01-25T17:54") == "Full moon");
  assert(named("2024-01-18T03:53") == "First quarter");
  assert(named("2024-02-02T23:18") == "Last quarter");
  assert(named("2024-01-14T12:00") == "Waxing crescent");
  assert(named("2024-01-22T12:00") == "Waxing gibbous");
  assert(named("2024-01-29T12:00") == "Waning gibbous");
  assert(named("2024-02-06T12:00") == "Waning crescent");
  assert(std::string(Moon::name(Moon::Phase{})).empty());
  return 0;
}
