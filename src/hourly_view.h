#pragma once
#include <math.h>
#include <stdint.h>

namespace HourlyView {
inline bool validRain(float chance) { return chance >= 0 && chance <= 100; }
inline bool validSpeed(float speed) { return speed >= 0 && speed <= 1000; }

inline int windScale(float peak) {
  return validSpeed(peak) && peak > 60 ? static_cast<int>(ceilf(peak / 20)) * 20 : 60;
}

inline bool adjacent(int64_t first, int64_t second) {
  return first >= 0 && second == first + 60;
}

struct Window {
  int8_t first = -1, last = -1;
};

// Air readings are samples at their timestamps, not values for the previous hour.
template <typename Matches>
Window windowAround(const int64_t *minutes, uint8_t count, int anchor, Matches matches) {
  if (anchor < 0 || anchor >= count || minutes[anchor] < 0 || !matches(anchor)) return {};
  int first = anchor, last = anchor;
  while (first > 0 && adjacent(minutes[first - 1], minutes[first]) && matches(first - 1))
    --first;
  while (last + 1 < count && adjacent(minutes[last], minutes[last + 1]) && matches(last + 1))
    ++last;
  return {static_cast<int8_t>(first), static_cast<int8_t>(last)};
}

// Hourly hazards describe the preceding hour. Extend back to that hour's start
// only if its timestamp is present; never bridge a gap in readings or times.
template <typename Matches>
Window firstWindow(const int64_t *minutes, uint8_t count, Matches matches) {
  for (uint8_t i = 0; i < count; i++) {
    if (minutes[i] < 0 || !matches(i)) continue;
    const int8_t first = i > 0 && adjacent(minutes[i - 1], minutes[i]) ? i - 1 : i;
    while (i + 1 < count && adjacent(minutes[i], minutes[i + 1]) && matches(i + 1)) ++i;
    return {first, static_cast<int8_t>(i)};
  }
  return {};
}
}
