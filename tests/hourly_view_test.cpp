#include <cassert>
#include "../src/hourly_view.h"
#include "../src/timeline.h"

int main() {
  assert(HourlyView::windScale(NAN) == 60);
  assert(HourlyView::windScale(55) == 60);
  assert(HourlyView::windScale(60) == 60);
  assert(HourlyView::windScale(60.1f) == 80);
  assert(HourlyView::windScale(117) == 120);
  assert(HourlyView::validRain(0) && !HourlyView::validRain(NAN));
  assert(HourlyView::validSpeed(0) && !HourlyView::validSpeed(NAN));

  const int64_t start = DataParse::minuteOf("2026-12-26T22:00");
  const int64_t minutes[] = {start, start + 60, start + 120, start + 180, start + 300};
  const float gust[] = {35, 52, 55, NAN, 65};
  auto window = HourlyView::firstWindow(minutes, 5, [&](uint8_t i) {
    return gust[i] >= Timeline::STRONG_GUST_KMH;
  });
  assert(window.first == 0 && window.last == 2);  // 22:00-00:00, not until 03:00.
  window = HourlyView::firstWindow(minutes, 5, [](uint8_t i) { return i >= 3; });
  assert(window.first == 2 && window.last == 3);  // Time gap splits the window.
  window = HourlyView::firstWindow(minutes, 5, [](uint8_t i) { return i == 4; });
  assert(window.first == 4 && window.last == 4);  // No preceding sample for start.
  window = HourlyView::firstWindow(minutes, 5, [](uint8_t) { return false; });
  assert(window.first == -1 && window.last == -1);

  const float aqi[] = {99, NAN, 130, 135, 120};
  auto poorAir = [&](uint8_t i) { return aqi[i] > 100; };
  window = HourlyView::windowAround(minutes, 5, 3, poorAir);
  assert(window.first == 2 && window.last == 3);  // No extension into missing readings or time gaps.
  window = HourlyView::windowAround(minutes, 5, 4, poorAir);
  assert(window.first == 4 && window.last == 4);
}
