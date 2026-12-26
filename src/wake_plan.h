#pragma once
#include <stdint.h>

// What a boot or wake refreshes. Boot covers power-on and every restart
// (reset, crash, brown-out); nothing is retained then, so all dashboards fetch.
namespace WakePlan {
enum class Wake : uint8_t { Boot, Timer, Power };

struct Plan {
  bool refresh;   // Start the refresh worker.
  bool forceAll;  // Fetch every dashboard now, ignoring their own intervals.
};

inline Plan plan(Wake wake, bool restored, bool refreshOnPower) {
  switch (wake) {
    case Wake::Timer:
      return {true, false};
    case Wake::Power:
      if (refreshOnPower) return {true, true};
      return {!restored, !restored};
    case Wake::Boot:
    default:
      return {true, true};
  }
}
}
