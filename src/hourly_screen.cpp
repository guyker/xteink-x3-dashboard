// The Next 32 hours screen; its pure rules are in hourly_view.h.
#include "weather_screens.h"

#include "data_parse.h"
#include "fonts.h"
#include "hourly_view.h"
#include "insights.h"
#include "timeline.h"

namespace {

// Convective energy (J/kg) that makes a storm possible, as on the Weather alerts.
constexpr float STORM_RISK_CAPE = 1000;

// An alert pill, and the hour its icon marks in the charts (-1 for none).
struct HourAlert {
  Insights::AlertIcon icon;
  bool severe;
  int8_t at;
  char text[Insights::ALERT_TEXT];
};

struct HourAlerts {
  HourAlert items[Insights::MAX_ALERTS];
  uint8_t count = 0;

  __attribute__((format(printf, 5, 6))) void add(Insights::AlertIcon icon, bool severe, int at,
                                                const char *format, ...) {
    if (count >= Insights::MAX_ALERTS) return;
    HourAlert &alert = items[count++];
    alert.icon = icon;
    alert.severe = severe;
    alert.at = static_cast<int8_t>(at);
    va_list args;
    va_start(args, format);
    vsnprintf(alert.text, sizeof(alert.text), format, args);
    va_end(args);
  }

  // Severe alerts first, each level keeping the order they were added in.
  void severeFirst() {
    HourAlert sorted[Insights::MAX_ALERTS];
    uint8_t n = 0;
    for (bool level : {true, false})
      for (uint8_t i = 0; i < count; i++)
        if (items[i].severe == level) sorted[n++] = items[i];
    memcpy(items, sorted, sizeof(HourAlert) * count);
  }
};

}  // namespace

// "HH:MM", with the weekday when the hour is on a later day than the first.
static String hourClock(const HourlyReport &hourly, const int64_t *minutes, int i) {
  const String &time = hourly.hours[i].time;
  const String hour = time.substring(11, 16);
  return minutes[i] / Timeline::MINUTES_PER_DAY == minutes[0] / Timeline::MINUTES_PER_DAY ?
      hour : String(weekdayName(time)) + " " + hour;
}

static String windowText(const HourlyReport &hourly, const int64_t *minutes,
                         HourlyView::Window window) {
  if (window.first == window.last) return hourClock(hourly, minutes, window.first);
  auto day = [&](int i) { return minutes[i] / Timeline::MINUTES_PER_DAY; };
  const String &start = hourly.hours[window.first].time, &end = hourly.hours[window.last].time;
  const String prefix = day(window.first) != day(0) ? String(weekdayName(start)) + " " : String();
  const String suffix = day(window.last) != day(window.first) ?
      String(weekdayName(end)) + " " : String();
  return prefix + start.substring(11, 13) + "-" + suffix + end.substring(11, 13);
}

// The 32-hour alerts with the Weather dashboard's thresholds and levels.
static void collectAlerts(const HourlyReport &hourly, const int64_t *minutes, HourAlerts &alerts) {
  using Insights::AlertIcon;
  alerts.count = 0;
  const uint8_t count = hourly.count;
  auto window = [&](HourlyView::Window w) { return windowText(hourly, minutes, w); };
  auto clock = [&](int i) { return hourClock(hourly, minutes, i); };
  auto storm = [&](uint8_t i) {
    const HourForecast &hour = hourly.hours[i];
    return hour.hasCode && Timeline::precipitationHazard(hour.code) == Timeline::Hazard::Storm;
  };
  float rain[FORECAST_HOURS], mm[FORECAST_HOURS], gust[FORECAST_HOURS], cape[FORECAST_HOURS],
      aqi[FORECAST_HOURS], dust[FORECAST_HOURS], uv[FORECAST_HOURS];
  for (uint8_t i = 0; i < count; i++) {
    const HourForecast &hour = hourly.hours[i];
    const bool known = minutes[i] >= 0;
    rain[i] = known && hour.hasRain && HourlyView::validRain(hour.rain) ? hour.rain : NAN;
    mm[i] = known ? hour.precipitation : NAN;
    gust[i] = known && HourlyView::validSpeed(hour.gust) ? hour.gust : NAN;
    cape[i] = known ? hour.cape : NAN;
    aqi[i] = known ? hour.aqi : NAN;
    dust[i] = known ? hour.dust : NAN;
    uv[i] = known ? hour.uv : NAN;
  }

  const HourlyView::Window storms = HourlyView::firstWindow(minutes, count, storm);
  if (storms.first >= 0) {
    int at = storms.first;
    while (at < storms.last && !storm(at)) at++;
    alerts.add(AlertIcon::Storm, true, at, "Storms %s", window(storms).c_str());
  } else {
    const int risk = Insights::peakIndex(cape, count);
    if (risk >= 0 && cape[risk] >= STORM_RISK_CAPE)
      alerts.add(AlertIcon::Storm, false, risk, "Storm risk %s", clock(risk).c_str());
  }

  const HourlyView::Window gusty = HourlyView::firstWindow(minutes, count, [&](uint8_t i) {
    return gust[i] >= Timeline::STRONG_GUST_KMH;
  });
  if (gusty.first >= 0)
    alerts.add(AlertIcon::Wind, true, Insights::peakIndex(gust, count), "Strong gusts %s",
               window(gusty).c_str());

  // Amounts are for the hour ending at each time, so hour 0 is already past.
  const int wettest = Insights::peakIndex(mm, count, 1);
  const float total = Insights::total(mm, count);
  bool rainAlert = false;
  if (wettest >= 0 && mm[wettest] >= Insights::DOWNPOUR_MM) {
    alerts.add(AlertIcon::Rain, true, wettest, "Downpour %s", clock(wettest).c_str());
    rainAlert = true;
  }
  if (total >= Insights::VERY_HEAVY_RAIN_MM) {
    alerts.add(AlertIcon::Rain, true, -1, "Very heavy rain %.0f mm", total);
    rainAlert = true;
  } else if (total >= Insights::HEAVY_RAIN_MM) {
    alerts.add(AlertIcon::Rain, false, -1, "Heavy rain %.0f mm", total);
    rainAlert = true;
  }
  const int wet = Insights::peakIndex(rain, count);
  if (!rainAlert && wet >= 0 && rain[wet] >= Insights::RAIN_LIKELY)
    alerts.add(AlertIcon::Rain, false, -1, "Rain %.0f%% at %s", rain[wet], clock(wet).c_str());

  const int air = Insights::peakIndex(aqi, count);
  if (const char *label = air < 0 ? nullptr : Insights::airAlert(aqi[air])) {
    const float limit = aqi[air] > Insights::AQI_UNHEALTHY ?
        Insights::AQI_UNHEALTHY : Insights::AQI_POOR;
    const HourlyView::Window w = HourlyView::windowAround(minutes, count, air, [&](uint8_t i) {
      return aqi[i] > limit;
    });
    if (w.first >= 0)
      alerts.add(AlertIcon::Air, aqi[air] > Insights::AQI_UNHEALTHY, air, "%s %s", label,
                 window(w).c_str());
  }
  const int dusty = Insights::peakIndex(dust, count);
  if (dusty >= 0 && dust[dusty] >= OutdoorActivity::DUST_TAG_UG_M3) {
    const HourlyView::Window w = HourlyView::windowAround(minutes, count, dusty, [&](uint8_t i) {
      return dust[i] >= OutdoorActivity::DUST_TAG_UG_M3;
    });
    if (w.first >= 0)
      alerts.add(AlertIcon::Dust, dust[dusty] >= Insights::SEVERE_DUST_UG_M3, dusty, "%s %s",
                 Insights::dustLevel(dust[dusty]), window(w).c_str());
  }
  const int sun = Insights::peakIndex(uv, count);
  if (sun >= 0 && uv[sun] >= Insights::UV_HIGH) {
    const bool veryHigh = uv[sun] >= Insights::UV_VERY_HIGH;
    alerts.add(AlertIcon::Uv, veryHigh, sun, "%s %s", veryHigh ? "Very high UV" : "High UV",
               clock(sun).c_str());
  }
  alerts.severeFirst();
}

// Pills right-aligned from the screen edge to `left`, styled as on the Weather
// dashboard: severe in black, warnings dotted, each with its pictogram.
static void drawAlertPills(const HourAlerts &alerts, int16_t left) {
  const GFXfont *font = &FreeSansBold9pt7b;
  constexpr int16_t top = 63, height = 30, icon = 28;
  auto pillWidth = [&](const String &label, bool withIcon) {
    return static_cast<int16_t>(textWidth(label, font) + 20 + (withIcon ? icon : 0));
  };
  int16_t widths[Insights::MAX_ALERTS];
  for (uint8_t i = 0; i < alerts.count; i++) widths[i] = pillWidth(alerts.items[i].text, true);
  const uint8_t placed = Insights::fitRow(widths, alerts.count, W - 28 - left, ALERT_GAP,
      [&](uint8_t hidden) { return pillWidth("+" + String(hidden), false); });
  int16_t x = W - 28;
  auto pill = [&](const String &label, int16_t width, bool severe,
                  const Insights::AlertIcon *kind) {
    x -= width;
    if (severe) {
      canvas.fillRoundRect(x, top, width, height, 6, 0);
    } else {
      fillDots(x + 3, top + 3, x + width - 3, top + height - 3);
      canvas.drawRoundRect(x, top, width, height, 6, 0);
      canvas.drawRoundRect(x + 1, top + 1, width - 2, height - 2, 5, 0);
    }
    int16_t textX = x + width / 2;
    if (kind) {
      drawAlertPictogram(*kind, x + 20, top + height / 2, severe);
      textX += icon / 2;
    }
    drawText(label, textX, top + 21, font, Align::Center, 1, severe ? 1 : 0);
    x -= ALERT_GAP;
  };
  if (placed < alerts.count) {
    const String more = "+" + String(alerts.count - placed);
    pill(more, pillWidth(more, false), alerts.items[placed].severe, nullptr);
  }
  for (int i = placed - 1; i >= 0; i--)
    pill(alerts.items[i].text, widths[i], alerts.items[i].severe, &alerts.items[i].icon);
}

// The alert's pictogram in a circle at its hour inside a chart.
static void drawAlertMarker(const HourAlert &alert, int16_t cx, int16_t cy) {
  canvas.fillCircle(cx, cy, 13, alert.severe ? 0 : 1);
  if (!alert.severe) {
    canvas.drawCircle(cx, cy, 13, 0);
    canvas.drawCircle(cx, cy, 12, 0);
  }
  drawAlertPictogram(alert.icon, cx, cy, alert.severe, 2);
}

// A black "L 6" or "H 21" tag with a degree ring, aligned to x at baseline y.
static void drawExtremeTag(char letter, float celsius, int16_t x, int16_t y, Align align) {
  const GFXfont *font = &FreeSansBold9pt7b;
  constexpr int16_t ring = 3;
  const String label = String(letter) + " " + String(lroundf(celsius));
  const int16_t labelWidth = textWidth(label, font);
  const int16_t width = labelWidth + degreeGap(ring) + 2 * ring + 12;
  const int16_t left = constrain(alignedX(x, width, align), 28, W - 28 - width);
  canvas.fillRoundRect(left, y - 16, width, 21, 5, 0);
  drawText(label, left + 6, y, font, Align::Left, 1, 1);
  const int16_t cx = left + 6 + labelWidth + degreeGap(ring) + ring;
  const int16_t cy = y - capHeight(font, 1) + ring;
  canvas.drawCircle(cx, cy, ring, 1);
  canvas.drawCircle(cx, cy, ring - 1, 1);
}

// An outlined tag (white inside) aligned to x at baseline y, kept within [minX, maxX].
static void drawOutlineTag(const String &label, int16_t x, int16_t y, Align align, int16_t minX,
                           int16_t maxX) {
  const GFXfont *font = &FreeSans9pt7b;
  const int16_t width = textWidth(label, font) + 10;
  const int16_t left = constrain(alignedX(x, width, align), minX, maxX - width);
  canvas.fillRoundRect(left, y - 15, width, 20, 5, 1);
  canvas.drawRoundRect(left, y - 15, width, 20, 5, 0);
  drawText(label, left + 5, y, font);
}

// "Dry, low 6 07:00, high 21 13:00" right-aligned at the title baseline when
// there are no alerts; left out if it doesn't fit after `left`.
static void drawSummary(const HourlyReport &hourly, const int64_t *minutes, bool dry,
                        float peakRain, int low, int high, int16_t left) {
  if (low < 0 || high < 0) return;
  const GFXfont *font = &FreeSans9pt7b;
  constexpr int16_t ring = 3;
  const String head = dry ? String("Dry") :
      isfinite(peakRain) ? "Rain up to " + String(lroundf(peakRain)) + "%" : String();
  const String a = (head.length() ? head + ", low " : String("Low ")),
               b = " " + hourly.hours[low].time.substring(11, 16) + ", high ",
               c = " " + hourly.hours[high].time.substring(11, 16);
  const float lowC = hourly.hours[low].temperature, highC = hourly.hours[high].temperature;
  auto tempWidth = [&](float celsius) {
    return textWidth(String(lroundf(celsius)), font) + degreeGap(ring) + 2 * ring;
  };
  const int16_t width = textWidth(a, font) + tempWidth(lowC) + textWidth(b, font) +
                        tempWidth(highC) + textWidth(c, font);
  int16_t x = W - 28 - width;
  if (x < left) return;
  x = drawText(a, x, 84, font);
  x = drawTemperature(lowC, x, 84, font, Align::Left, 1, ring);
  x = drawText(b, x, 84, font);
  x = drawTemperature(highC, x, 84, font, Align::Left, 1, ring);
  drawText(c, x, 84, font);
}

static void hourlyStipple(int16_t left, int16_t top, int16_t right, int16_t bottom) {
  for (int16_t y = top; y <= bottom; y += 3)
    for (int16_t x = left + ((y - top) / 3) % 2; x <= right; x += 3)
      canvas.drawPixel(x, y, 0);
}

static void hourlyDivider(int16_t x, int16_t top, int16_t bottom, bool midnight = false) {
  if (midnight) canvas.fillRect(x - 2, top, 5, bottom - top + 1, 1);
  for (int16_t y = top; y <= bottom; y += midnight ? 8 : 6)
    canvas.drawFastVLine(x, y, min<int16_t>(midnight ? 4 : 2, bottom - y + 1), 0);
}

void drawHourlyView(const Dashboard &data) {
  drawTopBar(data, LOCATION);
  const HourlyReport &hourly = data.hourly;
  if (!hourly.available || hourly.count == 0) {
    drawText("Hourly forecast unavailable", 28, 200, &FreeSansBold18pt7b);
    return;
  }
  constexpr int16_t left = 58, right = W - 64;
  constexpr uint8_t LABEL_EVERY = 4;  // Hours between time labels and icons.
  const float step = static_cast<float>(right - left) / (FORECAST_HOURS - 1);
  auto pointX = [&](float i) { return static_cast<int16_t>(lroundf(left + i * step)); };
  int64_t minutes[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++)
    minutes[i] = DataParse::minuteOf(hourly.hours[i].time.c_str());
  const int64_t start = minutes[0], end = minutes[hourly.count - 1];
  auto timeX = [&](int64_t minute) -> int16_t {
    if (start < 0 || end < start || minute < start || minute > end) return -1;
    for (uint8_t i = 0; i < hourly.count; i++) {
      if (minutes[i] == minute) return pointX(i);
      if (i > 0 && minutes[i - 1] >= 0 && minutes[i - 1] < minute && minute < minutes[i])
        return pointX(i - 1 + static_cast<float>(minute - minutes[i - 1]) /
                              (minutes[i] - minutes[i - 1]));
    }
    return -1;
  };
  static HourAlerts alerts;
  alerts.count = 0;
  if (!hourly.stale) collectAlerts(hourly, minutes, alerts);
  const int16_t titleEnd = drawText(alerts.count ? "NEXT 32 HOURS" : "NEXT 32 HOURS - TEMPERATURE",
                                    28, 84, &FreeSansBold9pt7b);
  float peakRain = NAN, rainTotal = NAN;
  bool missingRain = false;
  {
    float rain[FORECAST_HOURS], mm[FORECAST_HOURS];
    for (uint8_t i = 0; i < hourly.count; i++) {
      const HourForecast &hour = hourly.hours[i];
      const bool valid = hour.hasRain && HourlyView::validRain(hour.rain);
      missingRain |= !valid;
      rain[i] = valid ? hour.rain : NAN;
      mm[i] = hour.precipitation;
    }
    peakRain = Insights::maximum(rain, hourly.count);
    rainTotal = Insights::total(mm, hourly.count);
  }
  // Dry: every hour's chance known and under 20%, and no rain amount forecast.
  const bool dry = !missingRain && peakRain < 20 && !(rainTotal >= 0.1f);
  int low = -1, high = -1;
  for (uint8_t i = 0; i < hourly.count; i++) {
    if (!hourly.hours[i].hasTemperature) continue;
    if (low < 0 || hourly.hours[i].temperature < hourly.hours[low].temperature) low = i;
    if (high < 0 || hourly.hours[i].temperature > hourly.hours[high].temperature) high = i;
  }
  if (hourly.stale)
    drawText("STALE", W - 28, 84, &FreeSansBold9pt7b, Align::Right);
  else if (alerts.count)
    drawAlertPills(alerts, titleEnd + 12);
  else
    drawSummary(hourly, minutes, dry, peakRain, low, high, titleEnd + 16);

  constexpr int16_t shadeTop = 109, shadeBottom = 248, timeLabel = 118;
  // 32 hours cross one or two local midnights.
  struct Midnight { int16_t x = -1, halfWidth = 0; String label; };
  Midnight midnights[2];
  uint8_t midnightCount = 0;
  if (start >= 0) {
    for (int64_t m = start - start % Timeline::MINUTES_PER_DAY + Timeline::MINUTES_PER_DAY;
         m <= end && midnightCount < 2; m += Timeline::MINUTES_PER_DAY) {
      const int16_t x = timeX(m);
      if (x < 0) continue;
      Midnight &mark = midnights[midnightCount++];
      mark.x = x;
      for (uint8_t i = 1; i < hourly.count; i++) {
        if (minutes[i] < m) continue;
        const String &time = hourly.hours[i].time;
        mark.label = String(weekdayName(time)) + " " + String(time.substring(8, 10).toInt());
        break;
      }
      mark.halfWidth = textWidth(mark.label, &FreeSansBold9pt7b) / 2 + 3;
    }
  }
  // Night keeps hourlyStipple's dot grid at full darkness; across twilight
  // the same grid thins out in Bayer order, so the fade never adds ink.
  auto shade = [&](const Timeline::SunDay &day, int64_t a, int64_t b) {
    a = max(a, start);
    b = min(b, end);
    const int16_t x0 = timeX(a), x1 = timeX(b);
    if (x0 < 0 || x1 <= x0) return;
    static constexpr uint8_t bayer[4][4] = {
        {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int16_t x = x0; x < x1; x++) {
      const int64_t minute = a + (b - a) * (x - x0) / (x1 - x0);
      const uint8_t dark = Timeline::darkness(day, minute);
      if (!dark) continue;
      for (int16_t y = shadeTop; y <= shadeBottom; y += 3) {
        const int16_t row = (y - shadeTop) / 3, offset = x - x0 - row % 2;
        if (offset < 0 || offset % 3) continue;
        if (dark >= Timeline::FULL_DARK || bayer[row & 3][(offset / 3) & 3] < dark)
          canvas.drawPixel(x, y, 0);
      }
    }
  };
  for (uint8_t d = 0; start >= 0 && d < FORECAST_DAYS; d++) {
    const Timeline::SunDay &day = data.weather.sun[d];
    if (!day.available()) continue;
    const int64_t dayStart = day.rise - day.rise % Timeline::MINUTES_PER_DAY;
    if (dayStart + Timeline::MINUTES_PER_DAY <= start || dayStart > end) continue;
    shade(day, dayStart, day.rise);
    shade(day, day.set, dayStart + Timeline::MINUTES_PER_DAY);
    for (bool rise : {true, false}) {
      const int64_t minute = rise ? day.rise : day.set;
      const int16_t x = timeX(minute);
      if (x < 0) continue;
      hourlyDivider(x, shadeTop, shadeBottom);
      const int local = minute % Timeline::MINUTES_PER_DAY;
      char clock[6];
      snprintf(clock, sizeof(clock), "%02d:%02d", local / 60, local % 60);
      const String label = rise ? String("Sunrise ") + clock : String(clock) + " Sunset";
      const int16_t width = textWidth(label, &FreeSans9pt7b);
      // Beside the line, away from the night; the other side when a date
      // label is in the way, and pushed past the date as the last resort.
      auto collides = [&](int16_t at) {
        for (uint8_t m = 0; m < midnightCount; m++)
          if (abs(at + width / 2 - midnights[m].x) <= width / 2 + midnights[m].halfWidth + 12)
            return true;
        return false;
      };
      int16_t lx = constrain(rise ? x - width - 7 : x + 7, 28, W - 28 - width);
      if (collides(lx)) {
        const int16_t other = constrain(rise ? x + 7 : x - width - 7, 28, W - 28 - width);
        if (!collides(other)) lx = other;
      }
      for (uint8_t m = 0; m < midnightCount; m++) {
        const Midnight &mark = midnights[m];
        if (abs(lx + width / 2 - mark.x) <= width / 2 + mark.halfWidth + 4)
          lx = x < mark.x ? max(28, mark.x - mark.halfWidth - 5 - width) :
                            min(W - 28 - width, mark.x + mark.halfWidth + 5);
      }
      canvas.fillRect(lx - 2, timeLabel - 14, width + 4, 19, 1);
      drawText(label, lx, timeLabel, &FreeSans9pt7b);
    }
  }

  for (uint8_t m = 0; m < midnightCount; m++) {
    const Midnight &mark = midnights[m];
    hourlyDivider(mark.x, 124, shadeBottom, true);
    canvas.fillRect(mark.x - mark.halfWidth, timeLabel - 14, 2 * mark.halfWidth + 1, 19, 1);
    drawText(mark.label, mark.x, timeLabel, &FreeSansBold9pt7b, Align::Center);
  }

  float coldest = 1000, warmest = -1000;
  for (uint8_t i = 0; i < hourly.count; i++) {
    const HourForecast &hour = hourly.hours[i];
    if (hour.hasTemperature) {
      coldest = min(coldest, hour.temperature);
      warmest = max(warmest, hour.temperature);
    }
    if (isfinite(hour.feels)) {
      coldest = min(coldest, hour.feels);
      warmest = max(warmest, hour.feels);
    }
  }
  constexpr int16_t chartTop = 156, chartBottom = 236;
  auto pointY = [&](float t) {
    return warmest > coldest ?
        chartBottom - (t - coldest) * (chartBottom - chartTop) / (warmest - coldest) :
        (chartTop + chartBottom) / 2.0f;
  };

  // Feels-like as a dashed line under the temperature.
  float dashPhase = 0;
  bool anyFeels = false;
  for (uint8_t i = 1; i < hourly.count; i++) {
    const float a = hourly.hours[i - 1].feels, b = hourly.hours[i].feels;
    if (!isfinite(a) || !isfinite(b) || !HourlyView::adjacent(minutes[i - 1], minutes[i])) continue;
    anyFeels = true;
    const float x0 = pointX(i - 1), y0 = pointY(a), x1 = pointX(i), y1 = pointY(b);
    const float length = hypotf(x1 - x0, y1 - y0);
    for (float t = 0; t < length; t += 1) {
      if (fmodf(dashPhase + t, 10) < 5)
        canvas.fillRect(lroundf(x0 + (x1 - x0) * t / length),
                        lroundf(y0 + (y1 - y0) * t / length) - 1, 2, 2, 0);
    }
    dashPhase += length;
  }

  for (uint8_t i = 1; i < hourly.count; i++) {
    const auto &a = hourly.hours[i - 1], &b = hourly.hours[i];
    if (a.hasTemperature && b.hasTemperature && HourlyView::adjacent(minutes[i - 1], minutes[i]))
      thickLine(pointX(i - 1), pointY(a.temperature), pointX(i), pointY(b.temperature), 4);
  }
  // The first hour reads "Now" while it holds the current observation.
  const int64_t observed = DataParse::minuteOf(data.weather.observedAt.substring(0, 16).c_str());
  const bool nowFirst = !hourly.stale && data.weather.available && observed >= 0 &&
                        minutes[0] >= 0 && observed >= minutes[0] && observed < minutes[0] + 60;
  auto nearExtreme = [&](int i) {
    constexpr int near = LABEL_EVERY / 2;
    return (low >= 0 && abs(i - low) <= near) || (high >= 0 && abs(i - high) <= near);
  };
  for (uint8_t i = 0; i < hourly.count; i += LABEL_EVERY) {
    const HourForecast &hour = hourly.hours[i];
    const int16_t x = pointX(i);
    if (hour.hasTemperature && !nearExtreme(i)) {
      const int16_t y = lroundf(pointY(hour.temperature));
      canvas.fillCircle(x, y, 7, 0);
      canvas.fillCircle(x, y, 3, 1);
      const GFXfont *font = &FreeSansBold12pt7b;
      const String digits(static_cast<long>(lroundf(hour.temperature)));
      const int16_t width = textWidth(digits, font) + degreeGap(4) + 8;
      const int16_t labelHeight = capHeight(font, 1);
      canvas.fillRect(x - width / 2 - 2, y - 16 - labelHeight, width + 4, labelHeight + 2, 1);
      drawTemperature(hour.temperature, x, y - 16, font, Align::Center);
    }
    if (hour.hasCode) {
      const auto *day = Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS, minutes[i]);
      const int hourOfDay = hour.time.substring(11, 13).toInt();
      const bool isDay = day ? minutes[i] >= day->rise && minutes[i] < day->set :
          hourOfDay >= 6 && hourOfDay < 18;
      drawWeatherIcon(static_cast<int>(hour.code), isDay, x - 20, 254, 40);
    }
    drawText(i == 0 && nowFirst ? String("Now") : hour.time.substring(11, 16), x, 316,
             &FreeSansBold9pt7b, Align::Center);
  }
  // The lowest and highest hours: black points with L and H tags.
  for (int i : {low, high}) {
    if (i < 0 || (i == high && high == low)) continue;
    const int16_t x = pointX(i), y = lroundf(pointY(hourly.hours[i].temperature));
    canvas.fillCircle(x, y, 8, 0);
    if (i == low)
      drawExtremeTag('L', hourly.hours[i].temperature, x > right - 60 ? x - 12 : x + 12, y + 7,
                     x > right - 60 ? Align::Right : Align::Left);
    else
      drawExtremeTag('H', hourly.hours[i].temperature, x, y - 13, Align::Center);
  }

  canvas.fillRect(28, 330, W - 56, 2, 0);
  bool anyHumidity = false;
  for (uint8_t i = 0; i < hourly.count; i++) anyHumidity |= isfinite(hourly.hours[i].humidity);
  drawText(anyHumidity ? "RAIN CHANCE / HUMIDITY %" : "RAIN CHANCE %", 28, 356,
           &FreeSansBold9pt7b);
  drawText("WIND / GUSTS km/h", W - 28, 356, &FreeSansBold9pt7b, Align::Right);
  constexpr int16_t base = 450, height = 69, axisLeft = left - 12, axisRight = right + 12;
  const GFXfont *font = &FreeSans9pt7b;
  float wind[FORECAST_HOURS], gust[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++) {
    const HourForecast &hour = hourly.hours[i];
    wind[i] = hour.hasWind && HourlyView::validSpeed(hour.wind) ? hour.wind : NAN;
    gust[i] = HourlyView::validSpeed(hour.gust) ? hour.gust : NAN;
  }
  const int peak = Insights::peakIndex(gust, hourly.count);
  const int scale = HourlyView::windScale(fmaxf(Insights::maximum(wind, hourly.count),
                                              peak < 0 ? NAN : gust[peak]));
  auto windY = [&](float value) {
    return static_cast<int16_t>(base - lroundf(height * value / scale));
  };
  auto rainTop = [&](float chance) {
    return static_cast<int16_t>(base - (chance > 0 ? max(1L, lroundf(chance * height / 100)) : 0));
  };
  for (int fraction = 0; fraction <= 2; fraction++) {
    const int16_t y = windY(scale * fraction / 2);
    canvas.drawFastHLine(axisLeft - 4, y, 4, 0);
    canvas.drawFastHLine(axisRight + 1, y, 4, 0);
    drawText(String(fraction * 50), axisLeft - 8, y + 5, font, Align::Right);
    drawText(String(scale * fraction / 2), axisRight + 8, y + 5, font);
  }
  for (uint8_t m = 0; m < midnightCount; m++) hourlyDivider(midnights[m].x, 367, base - 1, true);
  canvas.drawFastHLine(axisLeft, base, axisRight - axisLeft + 1, 0);
  for (uint8_t i = 0; i < hourly.count; i++) {
    const HourForecast &hour = hourly.hours[i];
    const int16_t x = pointX(i);
    if (!hour.hasRain || !HourlyView::validRain(hour.rain)) {
      drawText("-", x, 474, font, Align::Center);
      continue;
    }
    const int16_t top = rainTop(hour.rain);
    if (top < base) {
      canvas.fillRect(x - 8, top, 17, base - top, 1);
      canvas.drawRect(x - 8, top, 17, base - top, 0);
      hourlyStipple(x - 7, top + 1, x + 7, base - 2);
    }
    if (i % LABEL_EVERY == 0)
      drawText(String(lroundf(hour.rain)) + "%", x, 474, font, Align::Center);
  }

  // Humidity: a light dotted line on the same 0-100 % axis as the rain chance.
  auto humidityY = [&](float value) { return base - value * height / 100; };
  for (uint8_t i = 1; i < hourly.count; i++) {
    const float a = hourly.hours[i - 1].humidity, b = hourly.hours[i].humidity;
    if (!isfinite(a) || !isfinite(b) || !HourlyView::adjacent(minutes[i - 1], minutes[i])) continue;
    const int16_t x0 = pointX(i - 1), x1 = pointX(i);
    for (int16_t x = x0; x < x1; x++)
      if (x % 4 == 0)
        canvas.fillRect(x, lroundf(humidityY(a + (b - a) * (x - x0) / (x1 - x0))) - 1, 2, 2, 0);
  }
  // The heaviest rain hour and the 32-hour total.
  float amounts[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++) amounts[i] = hourly.hours[i].precipitation;
  const int wettest = Insights::peakIndex(amounts, hourly.count, 1);
  const bool rainTag = wettest >= 0 && amounts[wettest] >= 1;
  if (rainTag) {
    char label[32];
    snprintf(label, sizeof(label), amounts[wettest] >= 9.5f ? "%.0f mm/h, %.0f mm total" :
             "%.1f mm/h, %.0f mm total", amounts[wettest], rainTotal);
    drawOutlineTag(label, pointX(wettest) + 14, 382, Align::Left, axisLeft, axisRight);
  }
  // Humidity is labelled only when it needs attention: the muggiest hour when
  // its dew point reaches MUGGY_DEW_POINT (Magnus formula), and the driest hour
  // at DRY_AIR_HUMIDITY or below.
  constexpr float MUGGY_DEW_POINT = 20, DRY_AIR_HUMIDITY = 30;
  auto dewPoint = [](float celsius, float humidity) {
    const float gamma = logf(humidity / 100) + 17.62f * celsius / (243.12f + celsius);
    return 243.12f * gamma / (17.62f - gamma);
  };
  int humid = -1, driest = -1;
  float muggiest = -100;
  for (uint8_t i = 0; i < hourly.count; i++) {
    const float value = hourly.hours[i].humidity, celsius = hourly.hours[i].temperature;
    if (!isfinite(value) || value <= 0) continue;
    if (isfinite(celsius)) {
      const float dew = dewPoint(celsius, value);
      if (dew >= MUGGY_DEW_POINT && dew > muggiest) { muggiest = dew; humid = i; }
    }
    if (value <= DRY_AIR_HUMIDITY && (driest < 0 || value < hourly.hours[driest].humidity))
      driest = i;
  }
  for (int i : {humid, driest}) {
    if (i < 0 || (i == driest && driest == humid)) continue;
    if (i == humid && rainTag && abs(i - wettest) < 8) continue;
    const int16_t x = pointX(i);
    drawOutlineTag(String(lroundf(hourly.hours[i].humidity)) + "%",
                   x > right - 30 ? x - 6 : x,
                   lroundf(humidityY(hourly.hours[i].humidity)) - 6,
                   x > right - 30 ? Align::Right : Align::Center, axisLeft, axisRight);
  }
  if (dry) {
    const GFXfont *bold = &FreeSansBold9pt7b;
    const int16_t width = textWidth("No rain in 32 h", bold) + 28, cx = (axisLeft + axisRight) / 2;
    canvas.fillRoundRect(cx - width / 2, 390, width, 26, 13, 1);
    canvas.drawRoundRect(cx - width / 2, 390, width, 26, 13, 0);
    canvas.drawRoundRect(cx - width / 2 + 1, 391, width - 2, 24, 12, 0);
    drawText("No rain in 32 h", cx, 409, bold, Align::Center);
  }

  auto joined = [&](uint8_t i) {
    return i > 0 && i < hourly.count && isfinite(wind[i - 1]) && isfinite(wind[i]) &&
        HourlyView::adjacent(minutes[i - 1], minutes[i]);
  };
  for (uint16_t color : {1, 0}) {
    for (uint8_t i = 0; i < hourly.count; i++) {
      if (joined(i)) {
        thickLine(pointX(i - 1), windY(wind[i - 1]), pointX(i), windY(wind[i]), color ? 4 : 2, color);
      } else if (isfinite(wind[i]) && !joined(i + 1)) {
        canvas.fillCircle(pointX(i), windY(wind[i]), color ? 3 : 2, color);
      }
    }
  }
  auto gustCap = [&](int16_t x, int16_t y, int16_t wind) {
    if (wind > y) {
      canvas.fillRect(x - 1, y, 3, wind - y, 1);
      canvas.drawFastVLine(x, y, wind - y + 1, 0);
    }
    canvas.fillRect(x - 4, y - 1, 9, 3, 1);
    canvas.drawFastHLine(x - 3, y, 7, 0);
  };
  for (uint8_t i = 0; i < hourly.count; i++) {
    if (!isfinite(gust[i])) continue;
    const int16_t y = windY(gust[i]);
    gustCap(pointX(i), y, isfinite(wind[i]) ? windY(wind[i]) : y);
  }
  int16_t gustLabelRight = -1, gustLabelY = 0;
  if (peak >= 0) {
    const int16_t x = pointX(peak);
    int16_t y = windY(gust[peak]) - 5;
    const GFXfont *bold = &FreeSansBold9pt7b;
    const String label(lroundf(gust[peak]));
    const int16_t width = textWidth(label, bold);
    for (int i = max(0, peak - 1); i <= peak + 1 && i < hourly.count; i++) {
      const auto &hour = hourly.hours[i];
      if (abs(pointX(i) - x) > width / 2 + 10) continue;
      if (hour.hasRain && HourlyView::validRain(hour.rain) && hour.rain > 0)
        y = min<int16_t>(y, rainTop(hour.rain) - 4);
      if (isfinite(wind[i])) y = min<int16_t>(y, windY(wind[i]) - 5);
    }
    canvas.fillRect(x - width / 2 - 2, y - 13, width + 4, 15, 1);
    drawText(label, x, y, bold, Align::Center);
    gustLabelRight = x + width / 2;
    gustLabelY = y;
  }

  // Each alert's pictogram at its hour: storms and downpours in the rain bars,
  // strong gusts beside the peak gust, UV under the temperature line, and the
  // others near the top of the rain chart.
  int8_t stormAt = -1;
  for (uint8_t k = 0; k < alerts.count; k++)
    if (alerts.items[k].icon == Insights::AlertIcon::Storm && alerts.items[k].severe)
      stormAt = alerts.items[k].at;
  for (uint8_t k = 0; k < alerts.count; k++) {
    const HourAlert &alert = alerts.items[k];
    const int i = alert.at;
    if (i < 0 || i >= hourly.count) continue;
    const int16_t x = pointX(i);
    const HourForecast &hour = hourly.hours[i];
    switch (alert.icon) {
      case Insights::AlertIcon::Uv:
        if (hour.hasTemperature)
          drawAlertMarker(alert, x, min<int16_t>(lroundf(pointY(hour.temperature)) + 30, 234));
        break;
      case Insights::AlertIcon::Rain:
        if (i == stormAt) break;
        [[fallthrough]];
      case Insights::AlertIcon::Storm:
        if (alert.severe) {
          const int16_t top = hour.hasRain && HourlyView::validRain(hour.rain) ?
              rainTop(hour.rain) : base;
          drawAlertMarker(alert, x, min<int16_t>((top + base) / 2, base - 14));
          break;
        }
        drawAlertMarker(alert, x, 390);
        break;
      case Insights::AlertIcon::Wind:
        if (gustLabelRight >= 0)
          drawAlertMarker(alert, min<int16_t>(gustLabelRight + 16, axisRight - 13), gustLabelY - 6);
        break;
      default:
        drawAlertMarker(alert, x, 390);
        break;
    }
  }
  canvas.drawRect(28, 492, 15, 11, 0);
  hourlyStipple(29, 493, 41, 501);
  int16_t legend = drawText("Rain chance", 50, 504, font) + 16;
  canvas.fillRect(legend, 497, 21, 2, 0);
  legend = drawText("Wind", legend + 27, 504, font) + 18;
  gustCap(legend + 4, 491, 502);
  legend = drawText("Gusts", legend + 16, 504, font);
  if (anyHumidity) {
    legend += 14;
    for (int16_t k = 0; k < 18; k += 4) canvas.fillRect(legend + k, 497, 2, 2, 0);
    legend = drawText("Humidity", legend + 24, 504, font);
  }
  if (anyFeels) {
    legend += 14;
    for (int16_t k = 0; k < 20; k += 10) canvas.fillRect(legend + k, 497, 5, 2, 0);
    legend = drawText("Feels like", legend + 26, 504, font);
  }
  if (missingRain) drawText("- No rain forecast", legend + 14, 504, font);
  drawText("PREV: Outside   NEXT: dashboard", W - 28, 522, &FreeSans9pt7b, Align::Right);
}
