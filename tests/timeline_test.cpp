#include <cassert>
#include <tuple>
#include <vector>
#include "../src/timeline.h"

using namespace Timeline;

int main() {
  const SunDay winter = sunDay("2026-12-25", "2026-12-25T06:38", "2026-12-25T16:41", 32.175f);
  const SunDay summer = sunDay("2026-06-21", "2026-06-21T05:31", "2026-06-21T19:49", 32.175f);
  assert(utcOffsetMinutes(winter, 34.907f) == 120);
  assert(utcOffsetMinutes(summer, 34.907f) == 180);
  assert(winter.available() && summer.available());
  assert(winter.civil == 27 && winter.twilight == 88);
  assert(summer.twilight > winter.twilight);
  assert(winter.dawn() == DataParse::minuteOf("2026-12-25T06:11"));
  assert(!sunDay("2026-12-24", "2026-12-25T06:38", "2026-12-25T16:41", 32.175f).available());
  assert(!sunDay("2026-12-25", "2026-12-25T16:41", "2026-12-25T06:38", 32.175f).available());
  assert(!sunDay("2026-12-25", "bad", "2026-12-25T16:41", 32.175f).available());

  assert(darkness(winter, winter.rise) == 0);
  assert(darkness(winter, winter.set) == 0);
  assert(darkness(winter, (winter.rise + winter.set) / 2) == 0);
  for (int i = 1; i < winter.twilight; i++) {
    const auto shade = darkness(winter, winter.rise - i);
    assert(shade > 0 && shade < FULL_DARK);
    assert(shade >= darkness(winter, winter.rise - i + 1));
    assert(shade == darkness(winter, winter.set + i));
  }
  assert(darkness(winter, winter.rise - winter.twilight) == FULL_DARK);
  assert(darkness(winter, winter.set + winter.twilight) == FULL_DARK);

  for (uint8_t shade = 0; shade <= FULL_DARK; shade++) {
    int ink = 0;
    for (int y = 0; y < 8; y++) {
      for (int x = 0; x < 8; x++) {
        const bool pixel = shadePixel(shade, x, y);
        ink += pixel;
        if (pixel) {
          assert(shadePixel(FULL_DARK, x, y));
          assert(!cloudPixel(x, y) && !rainPixel(x, y));  // Layers must stay distinct.
        }
      }
    }
    assert(ink == shade);  // One pixel per shade step, at most 16 of 64.
  }
  int rainInk = 0, cloudInk = 0, kept = 0;
  for (int y = 0; y < 8; y++) {
    for (int x = 0; x < 8; x++) {
      assert(!(cloudPixel(x, y) && rainPixel(x, y)));
      rainInk += rainPixel(x, y);
      cloudInk += cloudPixel(x, y);
      kept += veilKeeps(x, y);
    }
  }
  assert(rainInk == 32 && cloudInk == 8 && kept == 16);

  const SunDay days[] = {winter, sunDay("2026-12-26", "2026-12-26T06:39",
                                      "2026-12-26T16:42", 32.175f)};
  int64_t hours[] = {DataParse::minuteOf("2026-12-25T23:00"),
                     DataParse::minuteOf("2026-12-26T00:00"),
                     DataParse::minuteOf("2026-12-26T01:00")};
  assert(sunDayAt(days, 2, hours[0]) == &days[0]);
  assert(sunDayAt(days, 2, hours[1]) == &days[1]);
  assert(sunDayAt(days, 1, hours[1]) == nullptr);
  assert(consecutive(hours, 3));
  hours[2] += 60;
  assert(!consecutive(hours, 3));
  hours[2] = hours[1];
  assert(!consecutive(hours, 3));

  assert(precipitationHazard(95) == Hazard::Storm);
  assert(precipitationHazard(97) == Hazard::Storm);
  assert(precipitationHazard(99) == Hazard::Storm);
  assert(precipitationHazard(65) == Hazard::HeavyRain);
  assert(precipitationHazard(82) == Hazard::HeavyRain);
  assert(precipitationHazard(66) == Hazard::Ice);
  assert(precipitationHazard(85) == Hazard::Snow);
  assert(precipitationHazard(63) == Hazard::None);
  assert(precipitationHazard(45) == Hazard::None);
  assert(precipitationHazard(NAN) == Hazard::None);
  assert(airHazard(49.9f, 150, 149.9f) == Hazard::None);
  assert(airHazard(50, 150, NAN) == Hazard::Gust);
  assert(airHazard(0, NAN, 150) == Hazard::None);
  assert(airHazard(50, 150, 150) == Hazard::Dust);

  const Hazard samples[] = {Hazard::Dust, Hazard::Storm, Hazard::Storm,
                            Hazard::HeavyRain, Hazard::None, Hazard::Dust};
  using Window = std::tuple<Hazard, int, int>;
  std::vector<Window> windows;
  hazardWindows(6, [&](uint8_t i) { return samples[i]; },
                 [&](Hazard h, uint8_t first, uint8_t last) {
                   windows.emplace_back(h, first, last);
                 });
  const std::vector<Window> expected = {
      {Hazard::Storm, 0, 2}, {Hazard::HeavyRain, 2, 3}, {Hazard::Dust, 4, 5}};
  assert(windows == expected);
}
