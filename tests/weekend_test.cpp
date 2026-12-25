#include <cassert>
#include "../src/weekend.h"

using Weekend::Phase;
using Weekend::phase;

int main() {
  constexpr int sunset = 16 * 60 + 40;  // 16:40
  assert(phase(5, 8 * 60, sunset) == Phase::FridayDay);
  assert(phase(5, sunset - 41, sunset) == Phase::FridayDay);
  assert(phase(5, sunset - 40, sunset) == Phase::FridayEve);  // candle lighting
  assert(phase(5, 23 * 60 + 59, sunset) == Phase::FridayEve);
  assert(phase(6, 0, sunset) == Phase::Shabbat);
  assert(phase(6, sunset + 39, sunset) == Phase::Shabbat);
  assert(phase(6, sunset + 40, sunset) == Phase::SaturdayNight);  // Havdalah
  assert(phase(6, 23 * 60, sunset) == Phase::SaturdayNight);
  for (int day = 0; day <= 4; day++) assert(phase(day, 12 * 60, sunset) == Phase::None);
  assert(phase(-1, 12 * 60, sunset) == Phase::None);
  assert(phase(5, -1, sunset) == Phase::None);
  assert(phase(5, 24 * 60, sunset) == Phase::None);
  // Unknown sunset falls back to 18:00.
  assert(phase(5, 17 * 60 + 19, -1) == Phase::FridayDay);
  assert(phase(5, 17 * 60 + 20, -1) == Phase::FridayEve);
  assert(phase(6, 18 * 60 + 40, -1) == Phase::SaturdayNight);
  return 0;
}
