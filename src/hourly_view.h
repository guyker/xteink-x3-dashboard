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

// Pass NAN for a missing chance or amount: an unknown hour is neither wet nor dry.
inline bool wetHour(float chance, float mm) {
  return (validRain(chance) && chance >= 50) || mm >= 0.1f;
}
inline bool dryHour(float chance, float mm) {
  return validRain(chance) && chance < 30 && mm >= 0 && mm < 0.1f;
}

// The first later hour that ends the current state: dry after rain, or rain
// after a dry spell. Hour 0 holds now; observed rain counts as wet even when
// its forecast doesn't. An unknown hour that isn't wet ends the search.
struct RainChange {
  int8_t index = -1;
  bool toDry = false;
};

template <typename Chance, typename Amount>
RainChange nextRainChange(uint8_t count, bool wetObserved, Chance chance, Amount mm) {
  if (count == 0) return {};
  const bool wetNow = wetObserved || wetHour(chance(0), mm(0));
  if (!wetNow && !dryHour(chance(0), mm(0))) return {};
  for (uint8_t i = 1; i < count; i++) {
    const float c = chance(i), m = mm(i);
    const bool wet = wetHour(c, m);
    if ((!validRain(c) || !isfinite(m)) && !wet) break;
    if (wetNow ? dryHour(c, m) : wet) return {static_cast<int8_t>(i), wetNow};
  }
  return {};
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
