#pragma once

#include <math.h>
#include <stdint.h>

namespace Pressure {

constexpr uint8_t HOURS = 24;
// Pressure axis spans at least this many hPa, so ordinary daily drift of a
// few hPa stays visibly gentle instead of filling the chart.
constexpr float MIN_SPAN_HPA = 10;

inline bool plausible(float hPa) { return isfinite(hPa) && hPa >= 850 && hPa <= 1100; }

// Hourly sea-level pressure for the last 24 hours, oldest first; hPa[HOURS - 1]
// is the hour of the latest reading. The newest `measured` slots come from
// readings (directly or interpolated between two); older slots were seeded
// from the first reading after a restart. Plain data so it can live in RTC memory.
struct History {
  int64_t lastHour;
  float hPa[HOURS];
  uint8_t valid;
  uint8_t measured;
};

inline void fill(History &history, int64_t hour, float hPa) {
  history.lastHour = hour;
  for (float &value : history.hPa) value = hPa;
  history.valid = 1;
  history.measured = 1;
}

// Whether slot `index` holds a measured value rather than a seeded one.
inline bool measured(const History &history, uint8_t index) {
  return history.valid == 1 && index + history.measured >= HOURS;
}

// Adds a reading taken at a local minute (DataParse::minuteOf). A reading in
// the same hour replaces that hour's value; each new hour drops the oldest
// value. Skipped hours are interpolated toward the new reading. Without usable
// history (first run, a gap of 24 hours or more, or the clock moving back more
// than one hour) every slot is set to the reading, giving a flat line.
inline void record(History &history, int64_t minute, float hPa) {
  if (minute < 0 || !plausible(hPa)) return;
  const int64_t hour = minute / 60;
  bool usable = history.valid == 1 && history.measured >= 1 && history.measured <= HOURS;
  for (float value : history.hPa) usable = usable && plausible(value);
  if (!usable || hour >= history.lastHour + HOURS || hour < history.lastHour - 1) {
    fill(history, hour, hPa);
    return;
  }
  if (hour <= history.lastHour) {  // Same hour, or a repeated hour after DST ends.
    history.hPa[HOURS - 1] = hPa;
    return;
  }
  const int shift = static_cast<int>(hour - history.lastHour);
  const float previous = history.hPa[HOURS - 1];
  for (int i = 0; i + shift < HOURS; i++) history.hPa[i] = history.hPa[i + shift];
  for (int k = 1; k <= shift; k++)
    history.hPa[HOURS - 1 - shift + k] = previous + (hPa - previous) * k / shift;
  history.lastHour = hour;
  history.measured = static_cast<uint8_t>(history.measured + shift < HOURS ?
                                          history.measured + shift : HOURS);
}

enum class Tendency : uint8_t { Unknown, Falling, Steady, Rising };

// Three-hour barometric tendency from measured slots only (a seeded flat
// history says nothing); a change under STEADY_HPA counts as steady.
constexpr uint8_t TENDENCY_HOURS = 3;
constexpr float STEADY_HPA = 0.5f;
inline Tendency tendency(const History &history) {
  if (history.valid != 1 || history.measured <= TENDENCY_HOURS) return Tendency::Unknown;
  const float latest = history.hPa[HOURS - 1];
  const float earlier = history.hPa[HOURS - 1 - TENDENCY_HOURS];
  if (!plausible(latest) || !plausible(earlier)) return Tendency::Unknown;
  const float change = latest - earlier;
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
