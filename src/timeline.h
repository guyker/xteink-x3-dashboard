#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include "data_parse.h"
#include "outdoor_activity.h"

namespace Timeline {
constexpr int MINUTES_PER_DAY = 1440;
constexpr uint8_t FULL_DARK = 16;
constexpr float STRONG_GUST_KMH = 50;
constexpr float HIGH_DUST_UG_M3 = 150;

struct SunDay {
  int64_t rise = -1, set = -1;
  int16_t civil = 0, twilight = 0;

  bool available() const { return rise >= 0 && set > rise && civil > 0 && twilight > civil; }
  int64_t dawn() const { return rise - civil; }
};

inline SunDay sunDay(const char *date, const char *rise, const char *set, float latitude) {
  const int64_t r = DataParse::minuteOf(rise), s = DataParse::minuteOf(set);
  if (r < 0 || s <= r || strncmp(date, rise, 10) != 0 ||
      strncmp(date, set, 10) != 0) return {};

  constexpr double rad = 0.017453292519943295;
  constexpr double minutesPerRadian = 4 / rad;
  const double phi = latitude * rad, horizon = sin(-0.833 * rad);
  // Infer the day's solar declination from the API's daylight duration.
  const double hourAngle = (s - r) / (2 * minutesPerRadian);
  const double a = sin(phi), b = cos(phi) * cos(hourAngle);
  const double declination = asin(horizon / hypot(a, b)) - atan2(b, a);
  auto offset = [&](double altitude) {
    const double c = (sin(altitude * rad) - a * sin(declination)) /
        (cos(phi) * cos(declination));
    return c >= -1 && c <= 1 ? lround((acos(c) - hourAngle) * minutesPerRadian) : 0L;
  };
  const long civil = offset(-6), twilight = offset(-18);
  if (civil <= 0 || twilight <= civil ||
      r % MINUTES_PER_DAY < twilight || s % MINUTES_PER_DAY + twilight >= MINUTES_PER_DAY)
    return {};
  return {r, s, static_cast<int16_t>(civil), static_cast<int16_t>(twilight)};
}

// Whole-hour offset of local time from UTC (DST included), inferred from the
// local solar noon midway between sunrise and sunset. The equation of time
// (under 17 minutes) stays well inside the half-hour rounding margin.
inline int utcOffsetMinutes(const SunDay &day, float longitude) {
  const int64_t noon = (day.rise + day.set) / 2 % MINUTES_PER_DAY;
  const double offset = noon - (720.0 - 4.0 * longitude);
  return static_cast<int>(lround(offset / 60.0)) * 60;
}

inline const SunDay *sunDayAt(const SunDay *days, size_t size, int64_t minute) {
  if (minute < 0) return nullptr;
  const int64_t midnight = minute - minute % MINUTES_PER_DAY;
  for (size_t i = 0; i < size; i++)
    if (days[i].available() && days[i].rise >= midnight &&
        days[i].rise < midnight + MINUTES_PER_DAY)
      return &days[i];
  return nullptr;
}

inline uint8_t darkness(const SunDay &day, int64_t minute) {
  const int64_t elapsed = minute < day.rise ? day.rise - minute :
                          minute > day.set ? minute - day.set : 0;
  if (elapsed == 0) return 0;
  if (elapsed >= day.twilight) return FULL_DARK;
  return 1 + (elapsed - 1) * (FULL_DARK - 1) / (day.twilight - 1);
}

inline bool shadePixel(uint8_t darkness, int16_t x, int16_t y) {
  // Keep night at 25% ink and stagger it away from the cloud-fill dots.
  static constexpr uint8_t bayer[4][4] = {
      {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  static constexpr uint8_t subpixel[2][2] = {{0, 2}, {3, 1}};
  const int col = x + 1;
  const uint8_t rank = 4 * bayer[y & 3][col & 3] + subpixel[(y >> 2) & 1][(col >> 2) & 1];
  return rank < darkness;
}

// The chart's see-through layers ink disjoint pixel sets, so overlapping layers
// add up instead of hiding each other: night shade (the background) uses odd
// columns of even rows, cloud dots even columns of even rows, and rain fill the
// odd rows. Lines, drops and labels are drawn above them in that order.
inline bool cloudPixel(int16_t x, int16_t y) { return x % 2 == 0 && x % 4 == y % 4; }
inline bool rainPixel(int16_t, int16_t y) { return y % 2 == 1; }

// A label's subtitle-style backing keeps a quarter of the ink underneath.
inline bool veilKeeps(int16_t x, int16_t y) { return (x + 2 * y) % 4 == 0; }

inline bool consecutive(const int64_t *minutes, uint8_t count) {
  if (count < 2 || minutes[0] < 0) return false;
  for (uint8_t i = 1; i < count; i++)
    if (minutes[i] != minutes[0] + i * 60) return false;
  return true;
}

enum class Hazard : uint8_t { None, Storm, Ice, HeavyRain, Snow, Dust, Gust };

inline Hazard precipitationHazard(float code) {
  using namespace WeatherCodes;
  const auto *condition = lookup(code);
  if (!condition) return Hazard::None;
  const Family family = condition->family;
  if (family == Family::Thunderstorm) return Hazard::Storm;
  if (condition->freezing && (isRain(family) || family == Family::Drizzle)) return Hazard::Ice;
  if (condition->severity == Severity::Heavy && isRain(family)) return Hazard::HeavyRain;
  if (isSnow(family)) return Hazard::Snow;
  return Hazard::None;
}

inline Hazard airHazard(float gust, float dustAtStart, float dustAtEnd) {
  // Mark an interval only when both samples indicate persistent high dust.
  if (isfinite(dustAtStart) && isfinite(dustAtEnd) &&
      dustAtStart >= HIGH_DUST_UG_M3 && dustAtEnd >= HIGH_DUST_UG_M3) return Hazard::Dust;
  if (isfinite(gust) && gust >= STRONG_GUST_KMH) return Hazard::Gust;
  return Hazard::None;
}

// Index zero ends at the left edge, outside the visible window.
template <typename At, typename Draw>
void hazardWindows(uint8_t count, At at, Draw draw) {
  for (uint8_t end = 1; end < count;) {
    const Hazard hazard = at(end);
    if (hazard == Hazard::None) {
      end++;
      continue;
    }
    const uint8_t start = end - 1;
    do { end++; } while (end < count && at(end) == hazard);
    draw(hazard, start, end - 1);
  }
}
}
