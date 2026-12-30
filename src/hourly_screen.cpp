// The Next 24 hours screen; its pure rules are in hourly_view.h.
#include "weather_screens.h"

#include "data_parse.h"
#include "fonts.h"
#include "hourly_view.h"
#include "insights.h"
#include "timeline.h"

static void drawHourlyAlerts(const HourlyReport &hourly, const int64_t *minutes, int16_t left) {
  const GFXfont *font = &FreeSansBold9pt7b;
  if (hourly.stale) {
    drawText("STALE", W - 28, 84, font, Align::Right);
    return;
  }
  auto day = [&](uint8_t i) { return minutes[i] / Timeline::MINUTES_PER_DAY; };
  auto clock = [&](uint8_t i) {
    const String &time = hourly.hours[i].time;
    const String hour = time.substring(11, 16);
    return day(i) == day(0) ? hour : String(weekdayName(time)) + " " + hour;
  };
  Insights::Alerts alerts;
  auto addWindow = [&](const char *label, HourlyView::Window window) {
    if (window.first < 0) return;
    if (window.first == window.last) {
      alerts.add("%s %s", label, clock(window.first).c_str());
    } else {
      const String &start = hourly.hours[window.first].time, &end = hourly.hours[window.last].time;
      const String prefix = day(window.first) != day(0) ? String(weekdayName(start)) + " " : String();
      const String suffix = day(window.last) != day(window.first) ?
          String(weekdayName(end)) + " " : String();
      alerts.add("%s %s%.2s-%s%.2s", label, prefix.c_str(), start.c_str() + 11,
                 suffix.c_str(), end.c_str() + 11);
    }
  };
  addWindow("Storms", HourlyView::firstWindow(minutes, hourly.count, [&](uint8_t i) {
    const HourForecast &hour = hourly.hours[i];
    return hour.hasCode && Timeline::precipitationHazard(hour.code) == Timeline::Hazard::Storm;
  }));

  float rain[FORECAST_HOURS], aqi[FORECAST_HOURS], dust[FORECAST_HOURS], uv[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++) {
    const HourForecast &hour = hourly.hours[i];
    rain[i] = minutes[i] >= 0 && hour.hasRain && HourlyView::validRain(hour.rain) ? hour.rain : NAN;
    aqi[i] = minutes[i] >= 0 ? hour.aqi : NAN;
    dust[i] = minutes[i] >= 0 ? hour.dust : NAN;
    uv[i] = minutes[i] >= 0 ? hour.uv : NAN;
  }
  const int wet = Insights::peakIndex(rain, hourly.count);
  if (wet >= 0 && rain[wet] >= Insights::RAIN_LIKELY)
    alerts.add("Rain %.0f%% at %s", rain[wet], clock(wet).c_str());
  addWindow("Strong gusts", HourlyView::firstWindow(minutes, hourly.count, [&](uint8_t i) {
    const float gust = hourly.hours[i].gust;
    return HourlyView::validSpeed(gust) && gust >= Timeline::STRONG_GUST_KMH;
  }));
  const int air = Insights::peakIndex(aqi, hourly.count);
  if (const char *label = air < 0 ? nullptr : Insights::airAlert(aqi[air])) {
    const float limit = aqi[air] > Insights::AQI_UNHEALTHY ?
        Insights::AQI_UNHEALTHY : Insights::AQI_POOR;
    addWindow(label, HourlyView::windowAround(minutes, hourly.count, air, [&](uint8_t i) {
      return aqi[i] > limit;
    }));
  }
  const int dusty = Insights::peakIndex(dust, hourly.count);
  if (dusty >= 0 && dust[dusty] >= OutdoorActivity::DUST_TAG_UG_M3)
    addWindow("Dust", HourlyView::windowAround(minutes, hourly.count, dusty, [&](uint8_t i) {
      return dust[i] >= OutdoorActivity::DUST_TAG_UG_M3;
    }));
  const int sun = Insights::peakIndex(uv, hourly.count);
  if (sun >= 0 && uv[sun] >= Insights::UV_HIGH)
    alerts.add("%s %s", uv[sun] >= Insights::UV_VERY_HIGH ? "Very high UV" : "High UV",
               clock(sun).c_str());

  auto pillWidth = [&](const String &label) { return textWidth(label, font) + 20; };
  int16_t widths[Insights::MAX_ALERTS];
  for (uint8_t i = 0; i < alerts.count; i++) widths[i] = pillWidth(alerts.text[i]);
  const uint8_t placed = Insights::fitRow(widths, alerts.count, W - 28 - left, ALERT_GAP,
      [&](uint8_t hidden) { return pillWidth("+" + String(hidden)); });
  const String more = placed < alerts.count ? "+" + String(alerts.count - placed) : String();
  int16_t x = W - 28;
  auto pill = [&](const String &label, int16_t width) {
    x -= width;
    canvas.fillRoundRect(x, 63, width, 30, 15, 0);
    drawText(label, x + width / 2, 84, font, Align::Center, 1, 1);
    x -= ALERT_GAP;
  };
  if (more.length()) pill(more, pillWidth(more));
  for (int i = placed - 1; i >= 0; i--) pill(alerts.text[i], widths[i]);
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
  const int16_t titleEnd = drawText("NEXT 24 HOURS - TEMPERATURE", 28, 84, &FreeSansBold9pt7b);
  drawHourlyAlerts(hourly, minutes, titleEnd + 12);

  constexpr int16_t shadeTop = 109, shadeBottom = 248, timeLabel = 118;
  const int64_t midnight = start - start % Timeline::MINUTES_PER_DAY + Timeline::MINUTES_PER_DAY;
  const int16_t midnightX = timeX(midnight);
  String dateLabel;
  if (midnightX >= 0) {
    for (uint8_t i = 1; i < hourly.count; i++) {
      if (minutes[i] < midnight) continue;
      const String &time = hourly.hours[i].time;
      dateLabel = String(weekdayName(time)) + " " + String(time.substring(8, 10).toInt());
      break;
    }
  }
  const int16_t dateHalfWidth = textWidth(dateLabel, &FreeSansBold9pt7b) / 2 + 3;
  const Timeline::SunDay *first = Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS, start);
  const Timeline::SunDay *last = Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS, end);
  for (const auto *day : {first, last == first ? nullptr : last}) {
    if (!day) continue;
    const int64_t dayStart = day->rise - day->rise % Timeline::MINUTES_PER_DAY;
    auto shade = [&](int64_t a, int64_t b) {
      const int16_t x0 = timeX(max(a, start)), x1 = timeX(min(b, end));
      if (x0 >= 0 && x1 > x0) hourlyStipple(x0, shadeTop, x1 - 1, shadeBottom);
    };
    shade(dayStart, day->rise);
    shade(day->set, dayStart + Timeline::MINUTES_PER_DAY);
    for (bool rise : {true, false}) {
      const int64_t minute = rise ? day->rise : day->set;
      const int16_t x = timeX(minute);
      if (x < 0) continue;
      hourlyDivider(x, shadeTop, shadeBottom);
      const int local = minute % Timeline::MINUTES_PER_DAY;
      char clock[6];
      snprintf(clock, sizeof(clock), "%02d:%02d", local / 60, local % 60);
      const String label = rise ? String("Sunrise ") + clock : String(clock) + " Sunset";
      const int16_t width = textWidth(label, &FreeSans9pt7b);
        int16_t lx = constrain(rise ? x - width - 7 : x + 7, 28, W - 28 - width);
        if (midnightX >= 0 && abs(lx + width / 2 - midnightX) <= width / 2 + dateHalfWidth + 4)
          lx = x < midnightX ? max(28, midnightX - dateHalfWidth - 5 - width) :
                               min(W - 28 - width, midnightX + dateHalfWidth + 5);
      canvas.fillRect(lx - 2, timeLabel - 14, width + 4, 19, 1);
      drawText(label, lx, timeLabel, &FreeSans9pt7b);
    }
  }

  if (midnightX >= 0) {
    hourlyDivider(midnightX, 124, shadeBottom, true);
    canvas.fillRect(midnightX - dateHalfWidth, timeLabel - 14, 2 * dateHalfWidth + 1, 19, 1);
    drawText(dateLabel, midnightX, timeLabel, &FreeSansBold9pt7b, Align::Center);
  }

  float low = 1000, high = -1000;
  for (uint8_t i = 0; i < hourly.count; i++) {
    if (!hourly.hours[i].hasTemperature) continue;
    low = min(low, hourly.hours[i].temperature);
    high = max(high, hourly.hours[i].temperature);
  }
  constexpr int16_t chartTop = 156, chartBottom = 236;
  auto pointY = [&](float t) {
    return high > low ? chartBottom - (t - low) * (chartBottom - chartTop) / (high - low)
                      : (chartTop + chartBottom) / 2.0f;
  };

  for (uint8_t i = 1; i < hourly.count; i++) {
    const auto &a = hourly.hours[i - 1], &b = hourly.hours[i];
    if (a.hasTemperature && b.hasTemperature && HourlyView::adjacent(minutes[i - 1], minutes[i]))
      thickLine(pointX(i - 1), pointY(a.temperature), pointX(i), pointY(b.temperature), 4);
  }
  for (uint8_t i = 0; i < hourly.count; i += 3) {
    const HourForecast &hour = hourly.hours[i];
    const int16_t x = pointX(i);
    if (hour.hasTemperature) {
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
    drawText(hour.time.substring(11, 16), x, 316, &FreeSansBold9pt7b, Align::Center);
  }

  canvas.fillRect(28, 330, W - 56, 2, 0);
  drawText("RAIN CHANCE %", 28, 356, &FreeSansBold9pt7b);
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
  if (midnightX >= 0) hourlyDivider(midnightX, 367, base - 1, true);
  canvas.drawFastHLine(axisLeft, base, axisRight - axisLeft + 1, 0);
  bool missingRain = false;
  for (uint8_t i = 0; i < hourly.count; i++) {
    const HourForecast &hour = hourly.hours[i];
    const int16_t x = pointX(i);
    if (!hour.hasRain || !HourlyView::validRain(hour.rain)) {
      missingRain = true;
      drawText("-", x, 474, font, Align::Center);
      continue;
    }
    const int16_t top = rainTop(hour.rain);
    if (top < base) {
      canvas.fillRect(x - 8, top, 17, base - top, 1);
      canvas.drawRect(x - 8, top, 17, base - top, 0);
      hourlyStipple(x - 7, top + 1, x + 7, base - 2);
    }
    if (i % 3 == 0)
      drawText(String(lroundf(hour.rain)) + "%", x, 474, font, Align::Center);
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
  }
  canvas.drawRect(28, 492, 15, 11, 0);
  hourlyStipple(29, 493, 41, 501);
  int16_t legend = drawText("Rain chance", 50, 504, font) + 16;
  canvas.fillRect(legend, 497, 21, 2, 0);
  legend = drawText("Wind", legend + 27, 504, font) + 18;
  gustCap(legend + 4, 491, 502);
  legend = drawText("Gusts", legend + 16, 504, font);
  if (missingRain) drawText("- No rain forecast", legend + 14, 504, font);
  drawText("PREV: Outside   NEXT: dashboard", W - 28, 522, &FreeSans9pt7b, Align::Right);
}
