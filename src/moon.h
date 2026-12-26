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

// Degrees of the Moon's centre above its rise/set altitude at a UTC minute.
// Uses the low-precision lunar series of the Astronomical Almanac (about 0.3
// degrees), so rise and set times are good to a few minutes. The rise/set
// altitude 0.7275 * parallax - 0.5667 accounts for parallax, refraction and
// the lunar semidiameter (Meeus ch. 15).
inline double horizonAltitude(int64_t utcMinute, double latitude, double longitude) {
  constexpr double rad = 3.14159265358979323846 / 180.0;
  const double days = 1721425.5 + static_cast<double>(utcMinute) / 1440.0 - 2451545.0;
  const double t = days / 36525.0;
  auto s = [&](double a, double b) { return sin((a + b * t) * rad); };
  auto c = [&](double a, double b) { return cos((a + b * t) * rad); };
  const double lambda = 218.32 + 481267.881 * t + 6.29 * s(135.0, 477198.87) -
      1.27 * s(259.3, -413335.36) + 0.66 * s(235.7, 890534.22) + 0.21 * s(269.9, 954397.74) -
      0.19 * s(357.5, 35999.05) - 0.11 * s(186.5, 966404.03);
  const double beta = 5.13 * s(93.3, 483202.02) + 0.28 * s(228.2, 960400.89) -
      0.28 * s(318.3, 6003.15) - 0.17 * s(217.6, -407332.21);
  const double parallax = 0.9508 + 0.0518 * c(135.0, 477198.87) + 0.0095 * c(259.3, -413335.36) +
      0.0078 * c(235.7, 890534.22) + 0.0028 * c(269.9, 954397.74);
  const double obliquity = (23.4393 - 0.013 * t) * rad;
  const double l = lambda * rad, b = beta * rad;
  const double x = cos(b) * cos(l), y = cos(b) * sin(l), z = sin(b);
  const double ascension = atan2(y * cos(obliquity) - z * sin(obliquity), x);
  const double declination = asin(y * sin(obliquity) + z * cos(obliquity));
  const double sidereal = (280.46061837 + 360.98564736629 * days + longitude) * rad;
  const double phi = latitude * rad;
  const double altitude = asin(sin(phi) * sin(declination) +
                               cos(phi) * cos(declination) * cos(sidereal - ascension));
  return altitude / rad - (0.7275 * parallax - 0.5667);
}

struct Crossing {
  int64_t minute = -1;  // UTC minute, as passed to horizonAltitude.
  bool rise = false;
};

// Moonrises and moonsets in [start, end], in time order. A day can have no
// rise or no set; at most `capacity` crossings are returned.
inline uint8_t crossings(int64_t start, int64_t end, double latitude, double longitude,
                         Crossing *out, uint8_t capacity) {
  constexpr int64_t step = 20;
  uint8_t count = 0;
  if (start < 0 || end <= start) return 0;
  double previous = horizonAltitude(start, latitude, longitude);
  for (int64_t a = start; a < end && count < capacity; a += step) {
    const int64_t b = a + step < end ? a + step : end;
    const double next = horizonAltitude(b, latitude, longitude);
    if ((previous <= 0) != (next <= 0)) {
      int64_t low = a, high = b;
      while (high - low > 1) {
        const int64_t mid = (low + high) / 2;
        if ((horizonAltitude(mid, latitude, longitude) <= 0) == (previous <= 0)) low = mid;
        else high = mid;
      }
      out[count++] = {high, next > 0};
    }
    previous = next;
  }
  return count;
}

}  // namespace Moon
