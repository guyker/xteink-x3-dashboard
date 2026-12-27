#include <cassert>
#include "../src/wake_plan.h"

using namespace WakePlan;

int main() {
  // Boot and restarts fetch every dashboard, whatever the option.
  for (int option = 0; option <= 1; option++) {
    const Plan boot = plan(Wake::Boot, false, option == 1);
    assert(boot.refresh && boot.forceAll);
  }
  // Timer wakes leave each dashboard to its own interval.
  const Plan timer = plan(Wake::Timer, true, true);
  assert(timer.refresh && !timer.forceAll);
  // Power refreshes everything when enabled, even with retained data.
  const Plan power = plan(Wake::Power, true, true);
  assert(power.refresh && power.forceAll);
  // Disabled: retained data is shown without a refresh; without it, fetch all.
  const Plan shown = plan(Wake::Power, usableWeather(true, false, 0), false);
  assert(!shown.refresh && !shown.forceAll);
  const Plan hourlyOnly = plan(Wake::Power, usableWeather(false, true, 24), false);
  assert(!hourlyOnly.refresh && !hourlyOnly.forceAll);
  const Plan empty = plan(Wake::Power, usableWeather(false, false, 0), false);
  assert(empty.refresh && empty.forceAll);
  const Plan emptyHourly = plan(Wake::Power, usableWeather(false, true, 0), false);
  assert(emptyHourly.refresh && emptyHourly.forceAll);
  return 0;
}
