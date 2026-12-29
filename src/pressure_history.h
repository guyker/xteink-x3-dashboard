#pragma once

#include <math.h>
#include <stdint.h>

namespace Pressure {

constexpr uint8_t HOURS = 24;
// Pressure axis spans at least this many hPa, so ordinary daily drift of a
// few hPa stays visibly gentle instead of filling the chart.
constexpr float MIN_SPAN_HPA = 10;

inline bool plausible(float hPa) { return isfinite(hPa) && hPa >= 850 && hPa <= 1100; }

// Recorded hourly sea-level pressure, oldest first, with the latest reading
// at hPa[HOURS - 1]. Zero means no reading. Plain data for RTC memory.
struct History {
  int64_t lastHour;
  float hPa[HOURS];
};

inline bool measured(const History &history, uint8_t index) {
  return index < HOURS && plausible(history.hPa[index]);
}

inline bool hasSegment(const History &history, uint8_t end) {
  return end > 0 && measured(history, end - 1) && measured(history, end);
}

inline bool hasLine(const History &history) {
  for (uint8_t end = 1; end < HOURS; end++)
    if (hasSegment(history, end)) return true;
  return false;
}

// Adds a reading taken at a local minute (DataParse::minuteOf). A reading in
// the same hour replaces that hour's value; each new hour drops the oldest
// value. Skipped hours stay empty. A gap of 24 hours or more, or the clock
// moving back more than one hour, starts a new history.
inline void record(History &history, int64_t minute, float hPa) {
  if (minute < 0 || !plausible(hPa)) return;
  const int64_t hour = minute / 60;
  if (!measured(history, HOURS - 1) || history.lastHour < 0 ||
      hour - history.lastHour >= HOURS || hour < history.lastHour - 1) {
    history = {};
    history.lastHour = hour;
  } else if (hour > history.lastHour) {
    const int shift = static_cast<int>(hour - history.lastHour);
    for (uint8_t i = 0; i < HOURS - 1; i++)
      history.hPa[i] = i + shift < HOURS ? history.hPa[i + shift] : 0;
    history.lastHour = hour;
  }
  history.hPa[HOURS - 1] = hPa;  // Also replaces a repeated hour after DST ends.
}

enum class Tendency : uint8_t { Unknown, Falling, Steady, Rising };

// Three-hour tendency needs consecutive readings; a change under STEADY_HPA
// counts as steady.
constexpr uint8_t TENDENCY_HOURS = 3;
constexpr float STEADY_HPA = 0.5f;
// Change over the last TENDENCY_HOURS, or NAN without consecutive readings.
inline float change(const History &history) {
  const uint8_t first = HOURS - 1 - TENDENCY_HOURS;
  for (uint8_t i = first; i < HOURS; i++)
    if (!measured(history, i)) return NAN;
  return history.hPa[HOURS - 1] - history.hPa[first];
}

inline Tendency tendency(const History &history) {
  const float change = Pressure::change(history);
  if (!isfinite(change)) return Tendency::Unknown;
  if (change >= STEADY_HPA) return Tendency::Rising;
  if (change <= -STEADY_HPA) return Tendency::Falling;
  return Tendency::Steady;
}

// Expands [low, high] around its middle to the minimum pressure span.
inline void range(float &low, float &high) {
  if (high - low >= MIN_SPAN_HPA) return;
  const float middle = (low + high) / 2;
  low = middle - MIN_SPAN_HPA / 2;
  high = middle + MIN_SPAN_HPA / 2;
}

}  // namespace Pressure
