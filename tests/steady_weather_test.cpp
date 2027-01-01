#include <cassert>
#include "../src/steady_weather.h"

int main() {
  using namespace SteadyWeather;
  const Current previous{125, 1, true, 20, 20, 9, 350, 17, 0, 2, 60, 12, 15, 10000, 1016, 45};
  Current current = previous;
  current.minute = 140;
  current.direction = 10;
  assert(stableNow(previous, current));
  assert(!stableNow(current, current));
  auto changed = current;
  changed.gust = NAN;
  assert(!stableNow(previous, changed));
  changed = current;
  changed.temperature += 3;
  assert(!stableNow(previous, changed));

  Hour hours[] = {
      {120, 1, 20, 10, 17, 0, 0, 2, 30, 0, 12, 45},
      {180, 1, 21, 11, 18, 5, 0, 2, 35, 0, 13, 49},
      {240, 1, 21, 11, 18, 5, 0, 2, 36, 0, 13, 49},
  };
  const auto read = [&](uint8_t i) { return hours[i]; };
  assert(stableThrough(current, 200, 3, read));
  assert(!stableThrough(current, 200, 2, read));
  hours[2].minute = 300;
  assert(!stableThrough(current, 200, 3, read));
  hours[2].minute = 240;
  hours[1].rain = 16;
  assert(!stableThrough(current, 200, 3, read));
  hours[1].rain = 5;
  hours[1].precipitation = 0.1f;
  assert(!stableThrough(current, 200, 3, read));
  hours[1].precipitation = 0;
  hours[1].dust = NAN;
  assert(!stableThrough(current, 200, 3, read));
}
