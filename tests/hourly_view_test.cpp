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

  // Next wet/dry change, hour 0 holding now.
  const auto change = [](const float *chance, const float *mm, uint8_t count, bool observed) {
    return HourlyView::nextRainChange(count, observed, [&](uint8_t i) { return chance[i]; },
                                      [&](uint8_t i) { return mm[i]; });
  };
  const float dryWet[] = {10, 10, 80, 10}, dryWetMm[] = {0, 0, 1, 0};
  auto next = change(dryWet, dryWetMm, 4, false);
  assert(next.index == 2 && !next.toDry);  // Rain from hour 2.
  next = change(dryWet, dryWetMm, 4, true);
  assert(next.index == 1 && next.toDry);   // Raining now: dry from hour 1, not "Rain from".
  const float wetDry[] = {88, 60, 20}, wetDryMm[] = {0.5f, 0.2f, 0};
  next = change(wetDry, wetDryMm, 3, false);
  assert(next.index == 2 && next.toDry);
  const float gap[] = {10, NAN, 80}, gapMm[] = {0, NAN, 1};
  assert(change(gap, gapMm, 3, false).index == -1);  // Unknown hour stops the search.
  const float unsure[] = {40, 80}, unsureMm[] = {0, 1};
  assert(change(unsure, unsureMm, 2, false).index == -1);  // Neither wet nor dry now.
  assert(change(unsure, unsureMm, 0, true).index == -1);
}
