// The 32-hour timeline chart on the main weather screen: daylight, temperature,
// rain, wind, hazards and pressure.
#include "weather_screens.h"

#include "data_parse.h"
#include "fonts.h"
#include "insights.h"
#include "moon.h"
#include "pressure_history.h"
#include "timeline.h"
#include "weather_codes.h"

struct DaylightWindow {
  int64_t start, end;
  int16_t left, right;
  // Sun days of the local dates the window touches, in order (null if unknown);
  // 32 hours reach at most three dates.
  const Timeline::SunDay *days[3] = {};
  uint8_t dayCount = 0;

  bool any() const {
    for (uint8_t i = 0; i < dayCount; i++)
      if (days[i]) return true;
    return false;
  }

  int16_t pointX(int64_t minute) const {
    return left + static_cast<int16_t>(((minute - start) * (right - left) + (end - start) / 2) /
                                       (end - start));
  }

  int64_t minuteAt(int16_t x) const {
    const int16_t span = right - left;
    return start + ((x - left) * (end - start) + span / 2) / span;
  }

  const Timeline::SunDay *dayAt(int64_t minute) const {
    const int64_t index = minute / Timeline::MINUTES_PER_DAY - start / Timeline::MINUTES_PER_DAY;
    return index >= 0 && index < dayCount ? days[index] : nullptr;
  }
};

// Baselines below the chart: the hour scale first, then the daylight labels.
static constexpr int16_t HOUR_LABEL_OFFSET = 25, DAYLIGHT_LABEL_OFFSET = 55;

static void drawDaylightLabels(const DaylightWindow &light, int16_t bottom) {
  const int16_t labelY = bottom + DAYLIGHT_LABEL_OFFSET, iconY = labelY - 8;
  constexpr int16_t iconSize = 20, timeGap = 6, labelGap = 11;
  constexpr int16_t firstLabel = 28, lastLabel = W - 28;
  const GFXfont *nameFont = &FreeSans12pt7b;
  if (!light.any()) {
    drawText("Daylight times unavailable", W / 2, labelY, &FreeSans12pt7b, Align::Center);
    return;
  }

  struct Label {
    String name;
    String times;
    SolarEvent event;
    int16_t tick, secondTick, left, width, timeOffset;
  };
  // Up to three events (dawn, sunrise, sunset) on each of three dates.
  Label labels[9];
  uint8_t count = 0;
  for (uint8_t d = 0; d < light.dayCount; d++) {
    const Timeline::SunDay *day = light.days[d];
    if (!day) continue;
    const int64_t times[] = {day->dawn(), day->rise, day->set};
    auto visible = [&](int64_t minute) { return minute >= light.start && minute <= light.end; };
    auto clockText = [](int64_t minute) {
      const int localMinute = minute % Timeline::MINUTES_PER_DAY;
      char clock[6];
      snprintf(clock, sizeof(clock), "%02d:%02d", localMinute / 60, localMinute % 60);
      return String(clock);
    };
    for (uint8_t i = 0; i < 3; i++) {
      const int64_t minute = times[i];
      if (!visible(minute)) continue;
      const auto event = static_cast<SolarEvent>(i);
      if (event == SolarEvent::Dawn && visible(day->rise)) {
        labels[count++] = {"Morning", clockText(minute) + ", " + clockText(day->rise),
                           event, light.pointX(minute), light.pointX(day->rise), 0, 0, 0};
        ++i;
      } else if (event == SolarEvent::Sunset) {
        labels[count++] = {solarEventText(event), clockText(minute), event,
                           light.pointX(minute), -1, 0, 0, 0};
      } else {
        // A standalone dawn or sunrise keeps the original regular label.
        labels[count++] = {String(solarEventText(event)) + " " + clockText(minute), "", event,
                           light.pointX(minute), -1, 0, 0, 0};
      }
    }
  }
  const GFXfont *timeFont = &FreeSansBold12pt7b;
  for (const GFXfont *candidate : {&FreeSansBold12pt7b, &FreeSans9pt7b}) {
    int16_t total = 0, minX = firstLabel;
    timeFont = candidate;
    for (uint8_t i = 0; i < count; i++) {
      Label &label = labels[i];
      label.timeOffset = iconSize + 5 + textWidth(label.name, nameFont);
      label.width = label.timeOffset;
      if (label.times.length()) {
        label.timeOffset += timeGap;
        label.width = label.timeOffset + textWidth(label.times, timeFont);
      }
      int16_t x = label.tick - label.width / 2;
      if (label.secondTick >= 0) x = (label.tick + label.secondTick - label.width) / 2;
      else if (label.event == SolarEvent::Dawn) x = label.tick - label.width - labelGap / 2;
      else if (label.event == SolarEvent::Sunrise) x = label.tick + labelGap / 2;
      label.left = max(x, minX);
      minX = label.left + label.width + labelGap;
      total += label.width + labelGap;
    }
    if (total - labelGap <= lastLabel - firstLabel) break;
  }
  int16_t limit = lastLabel;
  for (int i = count - 1; i >= 0; i--) {
    Label &label = labels[i];
    label.left = min<int16_t>(label.left, limit - label.width);
    limit = label.left - labelGap;
  }
  for (uint8_t i = 0; i < count; i++) {
    const Label &label = labels[i];
    const int16_t y = bottom + 4;
    canvas.drawFastVLine(label.tick, bottom + 1, y - bottom, 0);
    const int16_t endTick = label.secondTick >= 0 ? label.secondTick : label.tick;
    if (endTick != label.tick) canvas.drawFastVLine(endTick, bottom + 1, y - bottom, 0);
    const int16_t leader = constrain((label.tick + endTick) / 2, label.left,
                                     label.left + label.width - 1);
    canvas.drawLine(min(label.tick, leader), y, max(endTick, leader), y, 0);
    drawSolarEvent(label.event, label.left, iconY - iconSize / 2);
    drawText(label.name, label.left + iconSize + 5, labelY, nameFont);
    if (label.times.length())
      drawText(label.times, label.left + label.timeOffset, labelY, timeFont);
  }

  // Daytime shows the sun; at night the moon's phase disc appears only where
  // the moon is above the horizon.
  auto drawPhase = [&](int64_t begin, int64_t finish, bool day) {
    const int64_t a = max(begin, light.start), b = min(finish, light.end);
    if (a >= b) return;
    constexpr int16_t size = 22;
    const int16_t startX = light.pointX(a), endX = light.pointX(b);
    const int16_t center = (startX + endX) / 2;
    constexpr int16_t padding = size / 2 + 5;
    for (int16_t distance = 0; distance <= (endX - startX) / 2 - padding; distance++) {
      for (int x : {center - distance, center + distance}) {
        bool clear = true;
        for (uint8_t i = 0; i < count && clear; i++)
          clear = x + padding <= labels[i].left ||
                  x - padding >= labels[i].left + labels[i].width;
        if (!clear) continue;
        if (day) {
          drawWeatherIcon(WeatherCodes::Family::Clear, day, x - size / 2, iconY - size / 2, size);
          return;
        }
        const int64_t minute = light.minuteAt(x);
        const int64_t utc = utcCivilMinute(minute);
        if (Moon::horizonAltitude(utc, LOCATION_LATITUDE, LOCATION_LONGITUDE) <= 0)
          continue;
        drawMoonDisc(x, iconY, size / 2 - 2, Moon::at(utc));
        return;
      }
    }
  };
  // A night runs from the previous date's dusk (or midnight) to this date's
  // dawn; the last known date also gets its evening.
  const Timeline::SunDay *previous = nullptr;
  for (uint8_t d = 0; d < light.dayCount; d++) {
    const Timeline::SunDay *day = light.days[d];
    if (!day) {
      previous = nullptr;
      continue;
    }
    const int64_t midnight = day->rise - day->rise % Timeline::MINUTES_PER_DAY;
    const int64_t nightStart = previous ? previous->set + previous->twilight : midnight;
    drawPhase(nightStart, day->rise - day->twilight, false);
    drawPhase(day->rise, day->set, true);
    if (d + 1 == light.dayCount || !light.days[d + 1])
      drawPhase(day->set + day->twilight, midnight + Timeline::MINUTES_PER_DAY, false);
    previous = day;
  }
}

// Arrow centred on (x, y) about 11 px across: up, down or right (steady).
static void drawTendencyArrow(Pressure::Tendency tendency, int16_t x, int16_t y) {
  using Pressure::Tendency;
  if (tendency == Tendency::Rising) {
    canvas.fillTriangle(x, y - 6, x - 5, y - 1, x + 5, y - 1, 0);
    canvas.fillRect(x - 1, y - 1, 3, 7, 0);
  } else if (tendency == Tendency::Falling) {
    canvas.fillTriangle(x, y + 6, x - 5, y + 1, x + 5, y + 1, 0);
    canvas.fillRect(x - 1, y - 6, 3, 7, 0);
  } else if (tendency == Tendency::Steady) {
    canvas.fillTriangle(x + 6, y, x + 1, y - 5, x + 1, y + 5, 0);
    canvas.fillRect(x - 6, y - 1, 7, 3, 0);
  }
}

static void drawHazard(Timeline::Hazard hazard, int16_t x, int16_t y) {
  using Timeline::Hazard;
  switch (hazard) {
    case Hazard::Storm:
      canvas.fillTriangle(x + 2, y - 9, x - 7, y + 2, x + 2, y + 2, 0);
      canvas.fillTriangle(x - 2, y - 2, x + 7, y - 2, x - 3, y + 9, 0);
      break;
    case Hazard::Ice:
    case Hazard::HeavyRain:
      for (int16_t dx : {-6, 0, 6}) {
        const int16_t dy = dx == 0 ? -3 : 0;
        thickLine(x + dx + 2, y - 4 + dy, x + dx - 2, y + (hazard == Hazard::Ice ? 1 : 6) + dy, 3);
      }
      if (hazard == Hazard::Ice) canvas.fillRect(x - 8, y + 6, 17, 2, 0);
      break;
    case Hazard::Snow:
      thickLine(x, y - 8, x, y + 8, 2);
      thickLine(x - 7, y - 4, x + 7, y + 4, 2);
      thickLine(x - 7, y + 4, x + 7, y - 4, 2);
      break;
    case Hazard::Dust:
      for (int16_t dy : {-5, 0, 5}) {
        canvas.fillRect(x - 8, y + dy, 2, 2, 0);
        canvas.fillRect(x - 3 + (dy == 0 ? 3 : 0), y + dy, 9, 2, 0);
      }
      break;
    case Hazard::Gust:
      drawMiniIcon(2, x - 8, y - 8, 16);
      break;
    case Hazard::None:
      break;
  }
}

// Full-width chart: temperature curve, hourly rain bars and a shared light rail.
// Hazard lanes start at `laneStart`; the plot starts at `chartTop` or below the lanes.
// Subtitle-style backing for a label: thins the ink beneath it rather than
// hiding it, so the text stays readable on top of every chart layer.
static void veil(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
  for (int16_t y = max<int16_t>(0, y0); y <= min<int16_t>(H - 1, y1); y++)
    for (int16_t x = max<int16_t>(0, x0); x <= min<int16_t>(W - 1, x1); x++)
      if (!Timeline::veilKeeps(x, y)) canvas.drawPixel(x, y, 1);
}

void drawTimeline(const Dashboard &data, int16_t chartTop, int16_t laneStart,
                  int16_t bottom) {
  const HourlyReport &hourly = data.hourly;
  if (!hourly.available || hourly.count == 0) {
    drawText("Hourly forecast unavailable", 28, 445, &FreeSans12pt7b);
    return;
  }

  const int16_t left = 75, right = W - 37;
  const float step = static_cast<float>(right - left) / (FORECAST_HOURS - 1);
  auto pointX = [&](float index) { return left + index * step; };
  int64_t minutes[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++)
    minutes[i] = DataParse::minuteOf(hourly.hours[i].time.c_str());
  const bool connected = Timeline::consecutive(minutes, hourly.count);

  int16_t lane = laneStart;
  if (connected) {
    // All hazards share one lane. Each kind has its own gray; where a
    // precipitation window overlaps a wind/dust window, the bar splits into
    // precipitation (upper half) and air (lower half).
    struct Window {
      Timeline::Hazard hazard;
      int16_t a, b;
      bool air;
    };
    Window windows[2 * FORECAST_HOURS];
    uint8_t windowCount = 0;
    for (bool precipitation : {true, false}) {
      Timeline::hazardWindows(hourly.count, [&](uint8_t end) {
        const HourForecast &hour = hourly.hours[end];
        return precipitation ? Timeline::precipitationHazard(hour.hasCode ? hour.code : NAN) :
            Timeline::airHazard(hour.gust, hourly.hours[end - 1].dust, hour.dust);
      }, [&](Timeline::Hazard hazard, uint8_t first, uint8_t last) {
        if (windowCount < 2 * FORECAST_HOURS)
          windows[windowCount++] = {hazard, static_cast<int16_t>(lroundf(pointX(first))),
                                    static_cast<int16_t>(lroundf(pointX(last))), !precipitation};
      });
    }
    if (windowCount) {
      using Timeline::Hazard;
      // Each kind draws the lane's timeline line with its own texture.
      auto ink = [](Hazard hazard, int16_t x, int16_t dy) {
        switch (hazard) {
          case Hazard::Storm: return true;                                // solid
          case Hazard::HeavyRain: return x % 9 < 6;                       // long dashes
          case Hazard::Ice: return x % 12 < 6 || x % 12 == 8;             // dash and dot
          case Hazard::Snow: return x % 4 < 2;                            // dots
          case Hazard::Gust: return ((x + dy) & 1) == 0;                  // 50% gray
          case Hazard::Dust: return (x + dy) % 4 == 0;                    // diagonal hatch
          case Hazard::None: break;
        }
        return false;
      };
      auto at = [&](int16_t x, bool air) -> const Window * {
        for (uint8_t i = 0; i < windowCount; i++)
          if (windows[i].air == air && x >= windows[i].a && x <= windows[i].b) return &windows[i];
        return nullptr;
      };
      for (int16_t x = left; x <= right; x++) {
        const Window *wet = at(x, false), *air = at(x, true);
        if (!wet && !air) continue;
        for (int16_t dy = -3; dy <= 3; dy++) {
          // One 5 px line, or two 3 px lines with a 1 px gap where windows overlap.
          const Window *w = wet && air ? (dy < 0 ? wet : dy > 0 ? air : nullptr) :
              abs(dy) <= 2 ? (wet ? wet : air) : nullptr;
          if (w && ink(w->hazard, x, dy)) canvas.drawPixel(x, lane + dy, 0);
        }
      }
      for (uint8_t i = 0; i < windowCount; i++) {  // end ticks
        canvas.drawFastVLine(windows[i].a, lane - 5, 11, 0);
        canvas.drawFastVLine(windows[i].b, lane - 5, 11, 0);
      }
      // Icons on white tiles at window centres, nudged sideways to avoid each other.
      int16_t placed[2 * FORECAST_HOURS];
      uint8_t placedCount = 0;
      for (uint8_t i = 0; i < windowCount; i++) {
        const Window &w = windows[i];
        const int16_t centre = (w.a + w.b) / 2;
        auto free = [&](int16_t x) {
          for (uint8_t j = 0; j < placedCount; j++)
            if (abs(placed[j] - x) < 24) return false;
          return x - 11 >= left - 6 && x + 11 <= right + 6;
        };
        int16_t x = centre;
        for (int16_t d = 0; d <= 120 && !free(x); d++)
          x = free(centre + d) ? centre + d : centre - d;
        if (!free(x)) continue;
        placed[placedCount++] = x;
        canvas.fillRoundRect(x - 11, lane - 10, 23, 21, 4, 1);
        canvas.drawRoundRect(x - 11, lane - 10, 23, 21, 4, 0);
        drawHazard(w.hazard, x, lane);
      }
      lane += 19;
    }
  }
  const int16_t top = max<int16_t>(chartTop, lane - 5);
  const int64_t start = minutes[0], end = minutes[hourly.count - 1];
  const int16_t forecastRight = lroundf(pointX(hourly.count - 1));
  DaylightWindow light{start, end, left, forecastRight};
  if (connected && start >= 0)
    for (int64_t m = start; m / Timeline::MINUTES_PER_DAY <= end / Timeline::MINUTES_PER_DAY &&
                            light.dayCount < 3;
         m += Timeline::MINUTES_PER_DAY)
      light.days[light.dayCount++] = Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS, m);
  if (light.any()) {
    for (int16_t x = light.left; x <= light.right; x++) {
      const int64_t minute = light.minuteAt(x);
      const auto *day = light.dayAt(minute);
      if (!day) continue;
      const uint8_t darkness = Timeline::darkness(*day, minute);
      if (!darkness) continue;
      for (int16_t y = top; y < bottom; y++)
        if (Timeline::shadePixel(darkness, x, y)) canvas.drawPixel(x, y, 0);
    }
  }
  float low = 1000, high = -1000;
  for (uint8_t i = 0; i < hourly.count; i++) {
    if (!hourly.hours[i].hasTemperature) continue;
    low = min(low, hourly.hours[i].temperature);
    high = max(high, hourly.hours[i].temperature);
  }
  const bool hasTemperatures = high >= low;
  if (hasTemperatures && high - low < 6) {
    const float mid = (high + low) / 2;
    low = mid - 3;
    high = mid + 3;
  }
  auto pointY = [&](float t) {
    return bottom - (t - low) * (bottom - top) / (high - low);
  };

  if (hasTemperatures) {
    const float minTick = 19 * (high - low) / (bottom - top);
    const int tick = minTick <= 5 ? 5 : minTick <= 10 ? 10 :
        static_cast<int>(ceilf(minTick / 10)) * 10;
    for (int t = static_cast<int>(ceilf(low / tick)) * tick; t <= high; t += tick) {
      const int16_t y = lroundf(pointY(t));
      const GFXfont *labelFont = textWidth(String(t), &FreeSans12pt7b) + 10 <= left - 31 ?
          &FreeSans12pt7b : &FreeSans9pt7b;
      drawTemperature(t, 28, y + 6, labelFont, Align::Left, 1, 3);
    }
  }
  canvas.drawFastHLine(left - 6, bottom, right - left + 12, 0);

  // Cloud cover rises from the axis as a lightly stippled profile with an outline,
  // capped at the lower 55% so it rarely meets the rain hanging from the top.
  const int16_t span = bottom - top;
  const int16_t cloudSpan = span * 55 / 100;
  bool hasCloud = false;
  int16_t previousCloudTop = -1;
  for (int16_t x = left; hourly.count >= 2 && x <= right; x++) {
    const float f = (x - left) / step;
    const uint8_t i = min<int>(hourly.count - 2, static_cast<int>(f));
    const float from = hourly.hours[i].cloud, to = hourly.hours[i + 1].cloud;
    if (!isfinite(from) || !isfinite(to)) {
      previousCloudTop = -1;
      continue;
    }
    hasCloud = true;
    const float cover = constrain(from + (to - from) * (f - i), 0.0f, 100.0f);
    const int16_t height = lroundf(cover * cloudSpan / 100);
    const int16_t cloudTop = bottom - height;
    if (height > 0) {
      for (int16_t y = cloudTop + 2; y < bottom; y++)
        if (Timeline::cloudPixel(x, y)) canvas.drawPixel(x, y, 0);
      canvas.drawFastVLine(x, cloudTop, min<int16_t>(2, height), 0);
      if (previousCloudTop >= 0 && abs(previousCloudTop - cloudTop) > 1)
        canvas.drawFastVLine(x, min(previousCloudTop, cloudTop),
                             abs(previousCloudTop - cloudTop) + 1, 0);
    }
    previousCloudTop = cloudTop;
  }

  // Labels for the coming high and low; the rain label is placed clear of them.
  struct TemperatureLabel {
    float t;
    int16_t left, baseline, width;
  };
  TemperatureLabel temperatureLabels[2];
  uint8_t temperatureLabelCount = 0;
  if (hasTemperatures) {
    int highIndex = -1, lowIndex = -1;
    for (uint8_t i = 1; i < hourly.count; i++) {
      const HourForecast &hour = hourly.hours[i];
      if (!hour.hasTemperature) continue;
      if (highIndex < 0 || hour.temperature > hourly.hours[highIndex].temperature) highIndex = i;
      if (lowIndex < 0 || hour.temperature < hourly.hours[lowIndex].temperature) lowIndex = i;
    }
    for (int index : {highIndex, lowIndex}) {
      if (index < 0 || (index == lowIndex && lowIndex == highIndex)) continue;
      const float t = hourly.hours[index].temperature;
      const bool above = index == highIndex;
      const int16_t x = lroundf(pointX(index)), y = lroundf(pointY(t));
      int16_t baseline = above ? y - 9 : y + 24;
      if (!above && baseline > bottom - 2) baseline = y - 9;
      if (above && baseline - 17 < top) baseline = y + 24;
      const int16_t width =
          textWidth(String(static_cast<long>(lroundf(t))), &FreeSansBold12pt7b) + degreeGap(3) + 6;
      temperatureLabels[temperatureLabelCount++] = {
          t, static_cast<int16_t>(constrain(x - width / 2, left + 2, right - width)), baseline,
          width};
    }
  }

  // A dotted line at each midnight (32 hours cross one or two); the
  // translucent rain leaves it visible.
  int midnights[2];
  uint8_t midnightCount = 0;
  for (uint8_t i = 1; connected && i < hourly.count && midnightCount < 2; i++)
    if (hourly.hours[i].time.substring(11, 13) == "00") midnights[midnightCount++] = i;
  for (uint8_t m = 0; m < midnightCount; m++) {
    const int16_t x = lroundf(pointX(midnights[m]));
    for (int16_t y = top; y < bottom; y += 3) canvas.drawPixel(x, y, 0);
  }

  // Rain hangs from the chart top: a striped, see-through rounded cloud base
  // with staggered drops falling below it. The lowest drop's tip marks the rain chance.
  const int16_t barWidth = max<int16_t>(4, lroundf(step) - 8);
  auto rainHeight = [&](uint8_t i) -> int16_t {
    const HourForecast &hour = hourly.hours[i];
    if (!hour.hasRain) return 0;
    return span * constrain(static_cast<int>(lroundf(hour.rain)), 0, 100) / 100;
  };
  auto rainHead = [](int16_t height) -> int16_t {  // solid part of the curtain
    return height < 10 ? height : max<int16_t>(4, lroundf(height * 0.4f));
  };
  auto barLeft = [&](uint8_t i) -> int16_t {
    return lroundf(pointX(i - 0.5f)) - barWidth / 2;
  };

  // The wettest hour's "mm" label sits on a subtitle-style veil, preferably where
  // it covers the least rain:
  //  1. under its curtain, if no drop or cloud base of the bars it spans is touched;
  //  2. else inside the cloud bases, if every rainy bar it spans has a base at
  //     least as deep as the label;
  //  3. else under the deepest base it spans, over the drops.
  auto forEachDrop = [&](uint8_t i, auto &&visit) {
    const int16_t height = rainHeight(i);
    if (height < 10) return;
    const int16_t x = barLeft(i), head = rainHead(height);
    // Rows every 11 px up from the end: one centred drop, then a pair, alternating.
    uint8_t row = 0;
    for (int16_t tip = top + height; row == 0 || tip > top + head + 11; tip -= 11, row++) {
      if (row % 2 == 0) {
        visit(x + barWidth / 2, tip);
      } else {
        visit(x + 6, tip);
        visit(x + barWidth - 7, tip);
      }
    }
  };
  float millimetres[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++) millimetres[i] = hourly.hours[i].precipitation;
  const int wettest = Insights::peakIndex(millimetres, hourly.count, 1);
  const bool hasRainLabel =
      wettest > 0 && millimetres[wettest] >= 0.3f && hourly.hours[wettest].hasRain;
  constexpr int16_t PILL_DEPTH = 22;  // label rows below the chart top
  // The amount is bold like the temperature labels; the unit stays regular.
  char rainText[16] = "";
  static constexpr const char *RAIN_UNIT = " mm";
  bool showRainLabel = hasRainLabel;
  int16_t labelLeft = 0, labelBaseline = 0;
  int16_t boxLeft = 0, boxTop = 0, boxRight = -1, boxBottom = -1;
  auto touchesBox = [&](int16_t cx, int16_t tip) {
    return cx + 5 >= boxLeft && cx - 5 <= boxRight && tip + 2 >= boxTop &&
           tip - 13 <= boxBottom;
  };
  if (hasRainLabel) {
    snprintf(rainText, sizeof(rainText), "%.1f", millimetres[wettest]);
    const int16_t width = textWidth(rainText, &FreeSansBold12pt7b) +
        textWidth(RAIN_UNIT, &FreeSans12pt7b);
    auto place = [&](int16_t candidate) {
      labelLeft = constrain(candidate, left + 3, right - width - 3);
      boxLeft = labelLeft - 4;
      boxRight = labelLeft + width + 4;
      auto spanned = [&](uint8_t i) {
        const int16_t bx = barLeft(i);
        return bx + barWidth + 2 >= boxLeft && bx - 2 <= boxRight;
      };
      int16_t baseFloor = top;  // deepest cloud base under the label
      bool pillFits = true;
      for (uint8_t i = 1; i < hourly.count; i++) {
        if (!spanned(i)) continue;
        const int16_t height = rainHeight(i);
        baseFloor = max<int16_t>(baseFloor, top + rainHead(height));
        if (height > 0 && rainHead(height) < PILL_DEPTH) pillFits = false;
      }
      labelBaseline = max<int16_t>(top + rainHeight(wettest) + 22, baseFloor + 22);
      boxTop = labelBaseline - 18;
      boxBottom = labelBaseline + 3;
      bool clear = boxBottom <= bottom - 1;
      for (uint8_t i = 1; clear && i < hourly.count; i++)
        if (spanned(i))
          forEachDrop(i, [&](int16_t cx, int16_t tip) { clear = clear && !touchesBox(cx, tip); });
      if (!clear && pillFits) {
        boxTop = top + 1;
        boxBottom = top + PILL_DEPTH - 1;
        labelBaseline = top + 18;
      } else if (!clear) {
        labelBaseline = baseFloor + 22;
        boxTop = labelBaseline - 18;
        boxBottom = labelBaseline + 3;
      }
      for (uint8_t i = 0; i < temperatureLabelCount; i++) {
        const TemperatureLabel &label = temperatureLabels[i];
        if (boxRight + 2 >= label.left - 3 && boxLeft - 2 <= label.left + label.width + 3 &&
            boxBottom + 2 >= label.baseline - 20 && boxTop - 2 <= label.baseline + 3)
          return false;
      }
      return true;
    };
    // Centred on the wettest hour, else shifted up to three hours to clear a temperature label.
    const int16_t centred = lroundf(pointX(wettest - 0.5f)) - width / 2;
    bool placed = place(centred);
    for (int k = 1; !placed && k <= 3; k++)
      placed = place(centred + lroundf(k * step)) || place(centred - lroundf(k * step));
    if (!placed) showRainLabel = false;
  }
  auto drawDrop = [&](int16_t cx, int16_t tip) {  // tip is the drop's lowest pixel
    canvas.fillTriangle(cx, tip - 11, cx - 3, tip - 4, cx + 3, tip - 4, 0);
    canvas.fillCircle(cx, tip - 3, 3, 0);
  };
  // A cloud base: rain's own striped rows inside a solid outline, square at the
  // chart top and rounded below, so lower layers show between the stripes.
  auto rainBase = [&](int16_t x, int16_t height, int16_t radius) {
    for (int16_t y = top + 1; y < top + height; y++) {
      if (!Timeline::rainPixel(x, y)) continue;
      const int16_t rise = top + height - y;
      const int16_t inset = rise < radius ? radius - rise : 0;
      if (barWidth - 2 - 2 * inset > 0)
        canvas.drawFastHLine(x + 1 + inset, y, barWidth - 2 - 2 * inset, 0);
    }
    canvas.drawRoundRect(x, top, barWidth, height + 1, radius, 0);
    canvas.drawFastHLine(x, top, barWidth, 0);
  };
  for (uint8_t i = 1; i < hourly.count; i++) {
    const int16_t height = rainHeight(i);
    if (height <= 0) continue;
    const int16_t x = barLeft(i);
    if (height < 10) {
      rainBase(x, height, min<int16_t>(3, height / 2));
      continue;
    }
    rainBase(x, rainHead(height), 4);
    forEachDrop(i, drawDrop);
  }
  canvas.drawFastHLine(left - 6, top - 1, right - left + 12, 0);

  // Pressure uses its own 24-hour window ending at the latest reading.
  const Pressure::History &pressure = data.pressure;
  const bool hasPressure = Pressure::measured(pressure, Pressure::HOURS - 1);
  const float pressureStep = static_cast<float>(right - left) / (Pressure::HOURS - 1);
  float pressureLow = 2000, pressureHigh = 0;
  if (hasPressure) {
    for (uint8_t i = 0; i < Pressure::HOURS; i++) {
      if (!Pressure::measured(pressure, i)) continue;
      pressureLow = min(pressureLow, pressure.hPa[i]);
      pressureHigh = max(pressureHigh, pressure.hPa[i]);
    }
    Pressure::range(pressureLow, pressureHigh);
  }
  const int16_t pressureTop = top + 6, pressureBottom = bottom - 6;
  auto pressureY = [&](float p) {
    return pressureBottom - (p - pressureLow) * (pressureBottom - pressureTop) /
                                (pressureHigh - pressureLow);
  };
  if (hasPressure) {
    // Solid centre and dashed edges distinguish pressure from temperature.
    int dash = 0;
    for (uint8_t i = 1; i < Pressure::HOURS; i++) {
      if (!Pressure::hasSegment(pressure, i)) continue;
      const float x0 = left + (i - 1) * pressureStep, y0 = pressureY(pressure.hPa[i - 1]);
      const float x1 = left + i * pressureStep, y1 = pressureY(pressure.hPa[i]);
      const float length = max(0.5f, sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)));
      const float nx = -(y1 - y0) / length, ny = (x1 - x0) / length;
      const int steps = max(1, static_cast<int>(ceilf(max(fabsf(x1 - x0), fabsf(y1 - y0)))));
      for (int s = 0; s < steps; s++, dash++) {
        const float t = static_cast<float>(s) / steps;
        const float x = x0 + (x1 - x0) * t, y = y0 + (y1 - y0) * t;
        canvas.drawPixel(lroundf(x), lroundf(y), 0);
        if (dash % 9 >= 5) continue;
        canvas.drawPixel(lroundf(x + nx), lroundf(y + ny), 0);
        canvas.drawPixel(lroundf(x - nx), lroundf(y - ny), 0);
      }
      if (!Pressure::measured(pressure, i + 1)) canvas.drawPixel(lroundf(x1), lroundf(y1), 0);
    }
  }

  if (hasTemperatures) {
    // A 1 px white edge keeps the line crisp without hiding much beneath it.
    for (uint8_t pass = 0; pass < 2; pass++) {
      bool previous = false;
      float previousX = 0, previousY = 0;
      for (uint8_t i = 0; i < hourly.count; i++) {
        const HourForecast &hour = hourly.hours[i];
        if (!hour.hasTemperature) {
          previous = false;
          continue;
        }
        const float x = pointX(i), y = pointY(hour.temperature);
        if (previous) thickLine(previousX, previousY, x, y, pass ? 4 : 6, pass ? 0 : 1);
        previous = true;
        previousX = x;
        previousY = y;
      }
    }
  }

  if (connected)
    drawDaylightLabels(light, bottom);
  else
    drawText("Forecast time gap", W / 2, bottom + DAYLIGHT_LABEL_OFFSET,
             &FreeSans12pt7b, Align::Center);

  for (uint8_t i = 0; i < hourly.count; i++) {
    const String hour = hourly.hours[i].time.substring(11, 13);
    if (hour.toInt() % 3 == 0)
      drawText(hour, lroundf(pointX(i)), bottom + HOUR_LABEL_OFFSET, &FreeSans12pt7b,
               Align::Center);
  }

  // Scale markers in the right gutter: rain hangs from the top, cloud rises from the floor.
  drawMiniIcon(0, right + 14, top + 2, 14);
  if (hasCloud) drawWeatherIcon(WeatherCodes::Family::Overcast, true, right + 12, bottom - 18, 17);

  // Labels for the coming high and low and for the wettest hour, top-most.
  for (uint8_t i = 0; i < temperatureLabelCount; i++) {
    const TemperatureLabel &label = temperatureLabels[i];
    veil(label.left - 3, label.baseline - 20, label.left + label.width + 2, label.baseline + 3);
    drawTemperature(label.t, label.left, label.baseline, &FreeSansBold12pt7b, Align::Left, 1, 3);
  }
  if (showRainLabel) {
    veil(boxLeft, boxTop, boxRight, boxBottom);
    drawText(rainText, labelLeft, labelBaseline, &FreeSansBold12pt7b);
    drawText(RAIN_UNIT, labelLeft + textWidth(rainText, &FreeSansBold12pt7b), labelBaseline,
             &FreeSans12pt7b);
  }

  // The latest pressure at the right end of its line and each new day's name by
  // its midnight line, each on a veil placed clear of the other marks.
  struct Box {
    int16_t x0, y0, x1, y1;
  };
  Box taken[3];
  uint8_t takenCount = 0;
  auto overlaps = [](const Box &a, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
    return x1 >= a.x0 && x0 <= a.x1 && y1 >= a.y0 && y0 <= a.y1;
  };
  auto clearLabels = [&](const Box &b) {
    if (b.x0 < left + 2 || b.x1 > right || b.y0 < top + 1 || b.y1 > bottom - 2) return false;
    for (uint8_t i = 0; i < temperatureLabelCount; i++) {
      const TemperatureLabel &label = temperatureLabels[i];
      if (overlaps(b, label.left - 3, label.baseline - 20, label.left + label.width + 3,
                   label.baseline + 4))
        return false;
    }
    if (showRainLabel && overlaps(b, boxLeft, boxTop, boxRight, boxBottom)) return false;
    for (uint8_t i = 0; i < takenCount; i++)
      if (overlaps(b, taken[i].x0 - 4, taken[i].y0, taken[i].x1 + 4, taken[i].y1)) return false;
    return true;
  };
  auto clear = [&](const Box &b) {
    if (!clearLabels(b)) return false;
    for (uint8_t i = 1; i < hourly.count; i++) {
      const int16_t height = rainHeight(i);
      if (height > 0 && overlaps(b, barLeft(i) - 2, top, barLeft(i) + barWidth + 2,
                                 top + height + 4))
        return false;
    }
    for (int16_t x = b.x0 - 3; hasTemperatures && x <= b.x1 + 3; x++) {
      const float f = constrain((x - left) / step, 0.0f, hourly.count - 1.0f);
      const uint8_t i = min<int>(hourly.count - 2, static_cast<int>(f));
      if (hourly.count < 2 || !hourly.hours[i].hasTemperature ||
          !hourly.hours[i + 1].hasTemperature)
        continue;
      const float t = hourly.hours[i].temperature +
          (hourly.hours[i + 1].temperature - hourly.hours[i].temperature) * (f - i);
      const float y = pointY(t);
      if (y + 5 >= b.y0 && y - 5 <= b.y1) return false;
    }
    return true;
  };
  auto boxedText = [&](const Box &b, const String &text, int16_t baseline, const GFXfont *font) {
    veil(b.x0, b.y0, b.x1, b.y1);
    drawText(text, b.x0 + 3, baseline, font);
    taken[takenCount++] = b;
  };
  if (hasPressure) {
    // The latest value, with an arrow for the three-hour tendency (rising,
    // falling or steady) once measured, beside the line near its right end:
    // above or below it, moving left up to four hours to stay clear of other marks.
    const float latest = pressure.hPa[Pressure::HOURS - 1];
    const Pressure::Tendency tendency = Pressure::tendency(pressure);
    const int16_t marker = tendency == Pressure::Tendency::Unknown ? 0 : 14;
    const String value = String(static_cast<int>(lroundf(latest)));
    bool placed = false;
    for (const GFXfont *font : {&FreeSansBold12pt7b, &FreeSans9pt7b}) {
      const bool large = font == &FreeSansBold12pt7b;
      const int16_t width = marker + textWidth(value, font) + 6;
      for (int k = 0; k <= 4 && !placed; k++) {
        const uint8_t i = Pressure::HOURS - 1 - k;
        if (!Pressure::measured(pressure, i)) break;
        const int16_t boxRight = lroundf(right - k * pressureStep);
        const int16_t y = lroundf(pressureY(pressure.hPa[i]));
        for (int16_t baseline : {static_cast<int16_t>(y - 5),
                                 static_cast<int16_t>(y + (large ? 24 : 18))}) {
          const Box b = {static_cast<int16_t>(boxRight - width),
                         static_cast<int16_t>(baseline - (large ? 20 : 15)),
                         boxRight, static_cast<int16_t>(baseline + 3)};
          if (!clear(b)) continue;
          veil(b.x0, b.y0, b.x1, b.y1);
          if (marker) drawTendencyArrow(tendency, b.x0 + 8, baseline - (large ? 8 : 6));
          drawText(value, b.x0 + 3 + marker, baseline, font);
          taken[takenCount++] = b;
          placed = true;
          break;
        }
      }
      if (placed) break;
    }
  }
  for (uint8_t m = 0; m < midnightCount; m++) {
    const int16_t midnightX = lroundf(pointX(midnights[m]));
    const String day = weekdayName(hourly.hours[midnights[m]].time);
    const int16_t width = textWidth(day, &FreeSansBold12pt7b) + 6;
    bool done = false;
    for (int16_t baseline = top + 22; !done && baseline <= bottom - 5; baseline += 3) {
      for (int16_t x0 : {static_cast<int16_t>(midnightX + 3),
                         static_cast<int16_t>(midnightX - 3 - width)}) {
        const Box b = {x0, static_cast<int16_t>(baseline - 19), static_cast<int16_t>(x0 + width),
                       static_cast<int16_t>(baseline + 4)};
        if (clear(b)) {
          boxedText(b, day, baseline, &FreeSansBold12pt7b);
          done = true;
          break;
        }
      }
    }
  }
}
