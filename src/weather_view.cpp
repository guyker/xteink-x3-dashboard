// The main weather screen (hero, middle band, timeline chart, day cards) and
// the Outside screen.
#include "weather_screens.h"

#include "calendar_events.h"
#include "event_icons.h"
#include "fonts.h"
#include "insights.h"
#include "pressure_history.h"
#include "schedule.h"
#include "timeline.h"
#include "weather_codes.h"
#include <time.h>

// Hero: condition icon, temperature, description, a 3-hour trend and today's range.
static constexpr int16_t HERO_RIGHT = 398;

// Today's event icons in the gap between the temperature and the outside panel.
static void drawHeroEvents(const Dashboard &data, int16_t temperatureEnd, int16_t right) {
  if (!DeviceProfile::CALENDAR || data.weather.observedAt.length() < 10) return;
  char date[Calendar::DATE];
  data.weather.observedAt.substring(0, 10).toCharArray(date, sizeof(date));
  Calendar::Event events[2];
  const uint8_t count = Calendar::eventsOn(data.events, date, events, 2);
  if (!count || events[0].icon == Calendar::Icon::None) return;
  constexpr int16_t top = 90, gap = 4, stackedSize = 40;
  const bool stack = count == 2 && events[1].icon != Calendar::Icon::None;
  const int16_t size = stack ? stackedSize : EVENT_ICON_SIZE;
  if (right - size < temperatureEnd + 14) return;
  if (!stack) {
    drawEventIcon(canvas, events[0].icon, right - size, top);
    return;
  }
  for (uint8_t i = 0; i < count; i++)
    drawSmallEventIcon(events[i].icon, right - size, top + i * (size + gap), size);
}

// Vertical thermometer left of the hero icon: a bulb at `bulbY` and a tube up to
// `top`, filled for -5..45 °C with ticks every 10 °C, and a warning marker above
// it when the feels-like temperature is freezing or hot.
static void drawThermometer(const WeatherReport &weather, int16_t cx, int16_t top, int16_t bulbY) {
  constexpr float MIN_C = -5, MAX_C = 45;
  constexpr int16_t bulb = 8;
  const int16_t low = bulbY - bulb - 2, high = top + 4;
  const auto levelY = [&](float celsius) {
    const float f = fminf(fmaxf((celsius - MIN_C) / (MAX_C - MIN_C), 0), 1);
    return static_cast<int16_t>(lroundf(low - f * (low - high)));
  };
  canvas.drawRoundRect(cx - 4, top, 9, bulbY - top, 4, 0);
  canvas.fillCircle(cx, bulbY, bulb, 0);
  if (isfinite(weather.temperatureC)) {
    const int16_t level = levelY(weather.temperatureC);
    canvas.fillRect(cx - 2, level, 5, bulbY - level, 0);
  }
  for (int16_t c = 0; c <= 40; c += 10) canvas.drawFastHLine(cx - 9, levelY(c), 4, 0);
  using OutdoorActivity::TemperatureTag;
  const TemperatureTag tag = OutdoorActivity::temperatureTag(weather.feelsLikeC);
  // Clear of the tube: the octagon when freezing or extremely hot, else the triangle.
  if (weather.stale) return;
  if (tag == TemperatureTag::Freezing || tag == TemperatureTag::ExtremeHeat)
    drawSevereMarker(cx, top - 14, 9);
  else if (tag == TemperatureTag::Hot) drawWarningMarker(cx, top - 14, 9);
}

static void drawCurrent(const Dashboard &data, bool narrow = false) {
  const WeatherReport &weather = data.weather;
  if (!weather.available) {
    drawText("Weather", 28, 105, &FreeSansBold18pt7b);
    drawText("unavailable", 28, 145, &FreeSansBold18pt7b);
    return;
  }
  // The thermometer spans the large digits, beside a slightly smaller icon.
  if (narrow) {
    drawThermometer(weather, 32, 98, 172);
    drawWeatherIcon(weather.weatherCode, weather.isDay, 42, 86, 96);
  } else {
    drawThermometer(weather, 24, 80, 162);
    drawWeatherIcon(weather.weatherCode, weather.isDay, 36, 64, 114);
  }
  const int16_t left = narrow ? 141 : 150, right = narrow ? 308 : HERO_RIGHT;
  const int16_t temperatureY = narrow ? 180 : 171;
  const int16_t descriptionY = narrow ? 224 : 214, rangeY = narrow ? 262 : 242;
  constexpr int16_t ring = 10, fallbackRing = 9;
  const String digits = String(static_cast<long>(lroundf(weather.temperatureC)));
  int16_t temperatureEnd;
  if (left + textWidth(digits, &LargeDigitsFont) + degreeGap(ring) + 2 * ring <= right) {
    temperatureEnd =
        drawTemperature(weather.temperatureC, left, temperatureY, &LargeDigitsFont, Align::Left, 1, ring);
  } else {
    const auto *font = &FreeSansBold24pt7b;
    const uint8_t size = left + textWidth(digits, font, 2) +
                         degreeGap(fallbackRing) + 2 * fallbackRing <= right ? 2 : 1;
    temperatureEnd =
        drawTemperature(weather.temperatureC, left, temperatureY, font, Align::Left, size, fallbackRing);
  }
  drawHeroEvents(data, temperatureEnd, right);

  const String description = WeatherCodes::description(weather.weatherCode);
  const GFXfont *descriptionFont = &FreeSansBold18pt7b;
  for (const auto *font : {&FreeSansBold12pt7b, &FreeSansBold9pt7b}) {
    if (textWidth(description, descriptionFont) <= right - 28) break;
    descriptionFont = font;
  }
  const int16_t descriptionEnd = drawText(description, 28, descriptionY, descriptionFont);
  const HourlyReport &hourly = data.hourly;
  constexpr uint8_t trendHour = 3;
  if (!weather.stale && hourly.available && !hourly.stale && hourly.dayCount() > trendHour &&
      hourly.hours[trendHour].hasTemperature &&
      Insights::notableChange(weather.temperatureC, hourly.hours[trendHour].temperature)) {
    const HourForecast &target = hourly.hours[trendHour];
    const String label = " by " + target.time.substring(11, 16);
    const int16_t width = 18 +
        textWidth(String(static_cast<long>(lroundf(target.temperature))), &FreeSansBold12pt7b) +
        degreeGap(3) + 6 + textWidth(label, &FreeSans12pt7b);
    const int16_t x = right - width;
    if (x >= descriptionEnd + 12) {
      drawTrendTriangle(x, descriptionY - 7, target.temperature > weather.temperatureC);
      const int16_t after = drawTemperature(target.temperature, x + 18, descriptionY,
                                            &FreeSansBold12pt7b, Align::Left, 1, 3);
      drawText(label, after, descriptionY, &FreeSans12pt7b);
    }
  }

  // The Outside screen keeps the main dashboard's larger fonts, closing up the
  // gaps (then shrinking) only if the line would run into the outside panel.
  const GFXfont *labelFont = &FreeSans12pt7b, *valueFont = &FreeSansBold12pt7b;
  const char *gap = "    ";
  const int16_t rangeRight = narrow ? 326 : right;
  const bool showFeels = !narrow ||
      (Insights::notableChange(weather.temperatureC, weather.feelsLikeC) &&
       !outsideFeelsInVerdict(data));
  const float temperatures[] = {weather.feelsLikeC, weather.highC, weather.lowC};
  const auto rangeWidth = [&]() {
    const String labels = showFeels ? String("Feels ") + gap + "High " : String("High ");
    int16_t width = textWidth(labels + gap + "Low ", labelFont);
    for (uint8_t i = showFeels ? 0 : 1; i < 3; i++)
      width += textWidth(String(static_cast<long>(lroundf(temperatures[i]))), valueFont) +
               degreeGap(3) + 6;
    return width;
  };
  if (narrow && 28 + rangeWidth() > rangeRight) gap = "  ";
  if (narrow && 28 + rangeWidth() > rangeRight) gap = " ";
  if (narrow && 28 + rangeWidth() > rangeRight) {
    labelFont = &FreeSans9pt7b;
    valueFont = &FreeSansBold9pt7b;
  }
  int16_t x = 28;
  if (showFeels) {
    x = drawText("Feels ", x, rangeY, labelFont);
    x = drawTemperature(weather.feelsLikeC, x, rangeY, valueFont, Align::Left, 1, 3);
  }
  x = drawText(showFeels ? String(gap) + "High " : String("High "), x, rangeY, labelFont);
  x = drawTemperature(weather.highC, x, rangeY, valueFont, Align::Left, 1, 3);
  x = drawText(String(gap) + "Low ", x, rangeY, labelFont);
  drawTemperature(weather.lowC, x, rangeY, valueFont, Align::Left, 1, 3);
  if (!narrow)
    for (int16_t gx = 28; gx <= right; gx += 4) canvas.drawPixel(gx, 254, 0);
}

// Key for the chart's pressure, cloud and rain marks, right-aligned at `right`.
// Returns its width; draws only if `draw` is true.
static int16_t drawChartLegend(bool pressure, int16_t right, int16_t baseline, bool draw) {
  const GFXfont *font = &FreeSans9pt7b;
  constexpr int16_t swatch = 14, inner = 4, between = 12;
  const char *labels[] = {"hPa", "cloud", "rain"};
  int16_t width = 0;
  for (uint8_t i = pressure ? 0 : 1; i < 3; i++)
    width += (width ? between : 0) + swatch + inner + textWidth(labels[i], font);
  if (!draw) return width;
  int16_t x = right - width;
  const int16_t mid = baseline - 6;
  for (uint8_t i = pressure ? 0 : 1; i < 3; i++) {
    if (i == 0) {
      for (int16_t dx = 0; dx < swatch; dx++) {
        canvas.drawPixel(x + dx, mid, 0);
        if (dx % 9 < 5) {
          canvas.drawPixel(x + dx, mid - 1, 0);
          canvas.drawPixel(x + dx, mid + 1, 0);
        }
      }
    } else if (i == 1) {
      for (int16_t y = mid - 4; y <= mid + 6; y++)
        for (int16_t dx = 0; dx < swatch; dx++)
          if ((dx % 4 == 0 && y % 4 == 0) || (dx % 4 == 2 && y % 4 == 2))
            canvas.drawPixel(x + dx, y, 0);
      canvas.drawFastHLine(x, mid - 6, swatch, 0);
      canvas.drawFastHLine(x, mid - 5, swatch, 0);
    } else {
      const int16_t cx = x + swatch / 2;
      for (int16_t y = mid - 7; y < mid - 3; y++)
        if (Timeline::rainPixel(x, y)) canvas.drawFastHLine(x + 2, y, swatch - 4, 0);
      canvas.drawRoundRect(x + 1, mid - 8, swatch - 2, 6, 2, 0);
      canvas.fillTriangle(cx, mid - 3, cx - 3, mid + 4, cx + 3, mid + 4, 0);
      canvas.fillCircle(cx, mid + 5, 3, 0);
    }
    x = drawText(labels[i], x + swatch + inner, baseline, font) + between;
  }
  return width;
}

// Section rule and title row: rain summary, then the daylight change if it
// fits, else the chart key.
static void drawChartTitle(const Dashboard &data, int16_t rule) {
  canvas.drawFastHLine(28, rule, W - 56, 0);
  const int16_t baseline = rule + 24;
  int16_t end = drawText("NEXT 32 HOURS", 28, baseline, &FreeSansBold12pt7b);
  const HourlyReport &hourly = data.hourly;
  if (!hourly.available || hourly.count < 2) return;
  if (hourly.stale) {
    drawText("STALE", end + 14, baseline, &FreeSansBold12pt7b);
    return;
  }
  float rain[FORECAST_HOURS];
  char clocks[FORECAST_HOURS][6];
  for (uint8_t i = 0; i < hourly.count; i++) {
    rain[i] = hourly.hours[i].hasRain ? hourly.hours[i].rain : NAN;
    hourly.hours[i].time.substring(11, 16).toCharArray(clocks[i], sizeof(clocks[i]));
  }
  // When the hours are dry, name the first later forecast day with likely
  // rain; the last hour's date counts only if that hour is before noon.
  const WeatherReport &weather = data.weather;
  const char *laterDay = nullptr;
  int laterChance = -1;
  const String &lastTime = hourly.hours[hourly.count - 1].time;
  if (weather.available && !weather.stale && lastTime.length() >= 13) {
    const String lastDate = lastTime.substring(0, 10);
    const bool morning = lastTime.substring(11, 13).toInt() < 12;
    for (uint8_t i = 0; i < FORECAST_DAYS && !laterDay; i++) {
      const ForecastDay &day = weather.forecast[i];
      if (day.date.length() < 10 || day.date < lastDate || (day.date == lastDate && !morning))
        continue;
      if (day.rainChance >= Insights::RAIN_LIKELY) {
        laterDay = weekdayName(day.date);
        laterChance = day.rainChance;
      }
    }
  }
  char text[64];
  Insights::rainSummary(rain, clocks, hourly.count, text, sizeof(text), laterDay, laterChance,
                        hourly.count);
  const GFXfont *summaryFont = &FreeSans12pt7b;
  end = drawText(text, end + 14, baseline, summaryFont);

  // The daylight change comes first; the chart key takes any room that is left.
  if (weather.available) {
    const uint8_t day = sunDayIndex(weather);
    for (bool shortForm : {false, true}) {
      if (Insights::daylightText(weather.forecast[day].daylightS,
                                 weather.forecast[day + 1].daylightS, shortForm, text,
                                 sizeof(text)) &&
          end + 16 + textWidth(text, summaryFont) <= W - 28) {
        drawText(text, W - 28, baseline, summaryFont, Align::Right);
        return;
      }
    }
  }
  const bool pressure = Pressure::hasLine(data.pressure);
  if (end + 20 + drawChartLegend(pressure, W - 28, baseline, false) <= W - 28)
    drawChartLegend(pressure, W - 28, baseline, true);
}

void drawDashboard(const Dashboard &data) {
  drawTopBar(data, LOCATION);
  drawCurrent(data);
  drawOutdoorPanel(data);
  bool noWarnings = false;
  const int16_t alertEnd = drawAlertBar(data, false, &noWarnings);
  const bool tall = data.weather.available &&
      alertEnd <= posterLeft(data.weather, data.events) - 12 - POSTER_ALERT_SPACE;
  if (!drawBand(data, BAND_TOP, tall, alertEnd, noWarnings)) drawAlertBar(data);
  drawChartTitle(data, CHART_RULE);
  drawTimeline(data, CHART_RULE + 46, CHART_RULE + 44, CHART_BOTTOM);
}

// Use the same civil-minute scale as the forecast timestamps.
static int64_t localNow(const WeatherReport &weather) {
  const time_t epoch = time(nullptr);
  if (!Schedule::clockValid(epoch)) return -1;
  const int64_t utc = DataParse::minuteOf("1970-01-01T00:00") + epoch / 60;
  const int64_t observed = DataParse::minuteOf(weather.observedAt.c_str());
  const int64_t local = utc + DeviceProfile::ZONE.offset(epoch);
  return local >= observed && observed >= 0 ? local : -1;
}

// The next sunrise or sunset when it is under an hour away: its icon and a
// bar that is full at 60 minutes. No background is cleared, so the hero shows
// through where they meet.
static void drawSunCountdown(const Dashboard &data, int64_t now) {
  const WeatherReport &weather = data.weather;
  if (!weather.available || weather.stale) return;
  const Timeline::SunDay *sun = Timeline::sunDayAt(weather.sun, FORECAST_DAYS, now);
  bool sunset = false;
  int minutes = 0;
  if (!sun || !Insights::sunCountdown(now, sun->rise, sun->set, sunset, minutes)) return;
  constexpr int16_t icon = 28, left = icon + 26, right = 308, top = 61, height = 11;
  drawSolarEvent(sunset ? SolarEvent::Sunset : SolarEvent::Sunrise, icon, top - 4);
  canvas.drawRoundRect(left, top, right - left, height, 3, 0);
  // A timeline from now (left) to the event, each column dithered by the light
  // at its time on a one-hour ramp: black an hour before sunrise to white at
  // sunrise, white an hour before sunset to black at sunset.
  static constexpr uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6},
                                          {3, 11, 1, 9}, {15, 7, 13, 5}};
  const int16_t span = right - left - 4;
  const int16_t fill = lroundf(span * minutes / 60.0f);
  for (int16_t dx = 0; dx < fill; dx++) {
    const float before = minutes - 60.0f * dx / span;  // Minutes still to the event.
    const float daylight = sunset ? before / 60 : 1 - before / 60;
    const int level = lroundf(16 * (1 - daylight));
    for (int16_t dy = 0; dy < height - 4; dy++) {
      const int16_t x = left + 2 + dx, y = top + 2 + dy;
      if (BAYER[y & 3][x & 3] < level) canvas.drawPixel(x, y, 0);
    }
  }
  // The event's moment, visible even where the ramp has reached white.
  if (fill > 0) canvas.fillRect(left + 2 + fill - 1, top - 3, 2, height + 6, 0);
}

void drawOutsideView(const Dashboard &data) {
  const int64_t now = localNow(data.weather);
  drawTopBar(data, LOCATION);
  drawCurrent(data, true);
  drawSunCountdown(data, now);
  drawOutdoorPanel(data, true);
  // The rest of the alert row shows what comes next.
  const int16_t alertEnd = drawAlertBar(data, true, nullptr, 290, true);
  if (alertEnd < W) drawAlertFill(data, now, alertEnd > 28 ? alertEnd + 18 : 28, W - 28, 290);
  canvas.drawFastHLine(28, 343, W - 56, 0);
  drawOutsideTiles(data);
}
