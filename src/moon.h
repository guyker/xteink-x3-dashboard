#pragma once

#include <math.h>
#include <stdint.h>

namespace Moon {

struct Phase {
  float illuminated = 0;  // Fraction of the visible disc that is sunlit, 0..1.
  bool waxing = true;
  bool valid = false;
};

// Moon phase at a UTC instant given in minutes since 0001-01-01 00:00
// (DataParse::minuteOf). Uses the low-precision phase angle from Meeus,
// Astronomical Algorithms ch. 48, accurate to about one percent of illumination.
inline Phase at(int64_t utcMinute) {
  Phase phase;
  if (utcMinute < 0) return phase;
  constexpr double degrees = 3.14159265358979323846 / 180.0;
  const double julianDay = 1721425.5 + static_cast<double>(utcMinute) / 1440.0;
  const double t = (julianDay - 2451545.0) / 36525.0;
  const double elongation = fmod(297.8501921 + 445267.1114034 * t, 360.0);
  const double sunAnomaly = fmod(357.5291092 + 35999.0502909 * t, 360.0);
  const double moonAnomaly = fmod(134.9633964 + 477198.8675055 * t, 360.0);
  const double d = elongation * degrees, m = sunAnomaly * degrees, mp = moonAnomaly * degrees;
  const double angle = 180.0 - elongation - 6.289 * sin(mp) + 2.100 * sin(m) -
                       1.274 * sin(2 * d - mp) - 0.658 * sin(2 * d) -
                       0.214 * sin(2 * mp) - 0.110 * sin(d);
  phase.illuminated = static_cast<float>((1.0 + cos(angle * degrees)) / 2.0);
  const double normalized = elongation < 0 ? elongation + 360.0 : elongation;
  phase.waxing = normalized < 180.0;
  phase.valid = true;
  return phase;
}

// Common name of the phase. New, full and the quarters cover roughly a day
// either side of the exact instant; empty for an invalid phase.
inline const char *name(const Phase &phase) {
  if (!phase.valid) return "";
  if (phase.illuminated < 0.03f) return "New moon";
  if (phase.illuminated > 0.97f) return "Full moon";
  if (fabsf(phase.illuminated - 0.5f) <= 0.06f)
    return phase.waxing ? "First quarter" : "Last quarter";
  if (phase.illuminated < 0.5f) return phase.waxing ? "Waxing crescent" : "Waning crescent";
  return phase.waxing ? "Waxing gibbous" : "Waning gibbous";
}

}  // namespace Moon
