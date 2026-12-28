#pragma once
#include <stdint.h>

// What a boot or wake refreshes. Boot covers power-on and every restart
// (reset, crash, brown-out); RTC memory is lost then (at most the microSD
// copy is restored, marked stale), so all dashboards fetch.
namespace WakePlan {
enum class Wake : uint8_t { Boot, Timer, Power };

struct Plan {
  bool refresh;   // Start the refresh worker.
  bool forceAll;  // Fetch every dashboard now, ignoring their own intervals.
};

inline bool usableWeather(bool currentAvailable, bool hourlyAvailable, uint8_t hourlyCount) {
  return currentAvailable || (hourlyAvailable && hourlyCount > 0);
}

inline Plan plan(Wake wake, bool usableCache, bool refreshOnPower) {
  switch (wake) {
    case Wake::Timer:
      return {true, false};
    case Wake::Power:
      if (refreshOnPower) return {true, true};
      return {!usableCache, !usableCache};
    case Wake::Boot:
    default:
      return {true, true};
  }
}
}
