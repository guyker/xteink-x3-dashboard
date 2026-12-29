// Parts of the weather screens: the outside panel, alert bar, day and poster
// cards, condition tiles and the middle band.
#include "weather_screens.h"

#include "calendar_events.h"
#include "data_parse.h"
#include "fonts.h"
#include "insights.h"
#include "outdoor_activity.h"
#include "timeline.h"
#include "weather_codes.h"
#include <initializer_list>

static constexpr int16_t DAY_ICON = 30, DAY_GAP = 10;

// Flips the pixels inside a rounded rectangle, giving white-on-black contents.
static void invertRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r) {
  for (int16_t py = y; py < y + h; py++) {
    const int16_t dy = py < y + r ? y + r - py : py >= y + h - r ? py - (y + h - r - 1) : 0;
    for (int16_t px = x; px < x + w; px++) {
      const int16_t dx = px < x + r ? x + r - px : px >= x + w - r ? px - (x + w - r - 1) : 0;
      if (dx * dx + dy * dy > r * r) continue;
      canvas.drawPixel(px, py, !canvas.getPixel(px, py));
    }
  }
}

// Arrow pointing where the wind blows to; `fromDegrees` is the meteorological direction.
static void drawWindArrow(int16_t x, int16_t y, float fromDegrees, int16_t size = 22) {
  const float to = (fromDegrees + 180) * DEG_TO_RAD;
  const float dx = sinf(to), dy = -cosf(to);
  const float cx = x + size / 2.0f, cy = y + size / 2.0f, r = size / 2.0f - 1;
  const float headX = cx + dx * r, headY = cy + dy * r;
  thickLine(cx - dx * r, cy - dy * r, headX - dx * 5, headY - dy * 5, 3);
  const float baseX = headX - dx * 9, baseY = headY - dy * 9;
  canvas.fillTriangle(lroundf(headX), lroundf(headY), lroundf(baseX - dy * 6),
                      lroundf(baseY + dx * 6), lroundf(baseX + dy * 6), lroundf(baseY - dx * 6), 0);
}

// Half-dial with a needle, for the air-quality tile.
static void drawGauge(int16_t x, int16_t y) {
  const float cx = x + 10, cy = y + 16, r = 10;
  float previousX = cx - r, previousY = cy;
  for (uint8_t i = 1; i <= 12; i++) {
    const float a = PI - i * PI / 12;
    const float nextX = cx + r * cosf(a), nextY = cy - r * sinf(a);
    thickLine(previousX, previousY, nextX, nextY, 2.5f);
    previousX = nextX;
    previousY = nextY;
  }
  thickLine(cx, cy, cx + 6, cy - 7, 2.5f);
  canvas.fillCircle(lroundf(cx), lroundf(cy), 2, 0);
}

static void outlookText(const Dashboard &data, const char *&title,
                        const char *&reason) {
  using OutdoorActivity::Status;
  const auto &outlook = data.outdoor;
  title = "No outlook";
  reason = nullptr;
  switch (outlook.status) {
    case Status::Go: title = "Go"; break;
    case Status::Layer: title = "Bring a layer"; reason = "Cool now or within the hour"; break;
    case Status::Rain:
      title = "Rain likely";
      if (outlook.wetNow) reason = "Wet conditions now";
      else if (outlook.rainChance < 60) reason = "Rain forecast within the hour";
      break;
    case Status::Wind: title = "Windy"; break;
    case Status::Heat: title = "Go later"; reason = "Hot now or within the hour"; break;
    case Status::Storm: title = "Stay in"; reason = "Thunderstorms now or soon"; break;
    case Status::Unavailable:
      if (outlook.snowOrFog) {
        title = "Use caution";
        reason = "Snow or fog now or within the hour";
      } else if (!data.weather.available || data.weather.stale) {
        reason = "Current weather unavailable";
      } else if (!data.hourly.available || data.hourly.stale) {
        reason = "Hourly forecast unavailable";
      } else {
        reason = "Incomplete next-hour readings";
      }
      break;
  }
  if (!reason) {
    if (outlook.status == Status::Wind) reason = "Strong wind within the hour";
    else if (outlook.status == Status::Rain) reason = "High rain chance within the hour";
    else reason = "Comfortable for the next hour";
  }
}

// A metric's level for its tile gauge: `fraction` 0..1 (NAN if
// unknown), threshold ticks as fractions and whether it warrants a warning.
struct TileGauge {
  float fraction = NAN;
  float ticks[5] = {};
  uint8_t tickCount = 0;
  bool warn = false;
};

static TileGauge linearGauge(float value, float maximum, std::initializer_list<float> ticks,
                             bool warn) {
  TileGauge g;
  if (!isfinite(value)) return g;
  g.fraction = fminf(fmaxf(value / maximum, 0), 1);
  for (const float t : ticks)
    if (g.tickCount < 5) g.ticks[g.tickCount++] = t / maximum;
  g.warn = warn;
  return g;
}

// US AQI bands (50, 100, 150, 200, 300, 500) each take an equal share.
static TileGauge aqiGauge(float aqi) {
  TileGauge g;
  if (!isfinite(aqi) || aqi < 0) return g;
  static constexpr float EDGES[] = {0, 50, 100, 150, 200, 300, 500};
  constexpr uint8_t bands = 6;
  g.fraction = 1;
  for (uint8_t i = 0; i < bands; i++) {
    if (aqi < EDGES[i + 1]) {
      g.fraction = (i + (aqi - EDGES[i]) / (EDGES[i + 1] - EDGES[i])) / bands;
      break;
    }
  }
  for (uint8_t i = 1; i < bands && g.tickCount < 5; i++) g.ticks[g.tickCount++] = float(i) / bands;
  g.warn = aqi > Insights::AQI_POOR;
  return g;
}

// Vertical gauge centred on `cx`, filled from the bottom, with ticks on its left.
static void drawTileGauge(const TileGauge &g, int16_t cx, int16_t top, int16_t bottom) {
  const int16_t height = bottom - top;
  canvas.drawRect(cx - 2, top, 5, height, 0);
  if (isfinite(g.fraction)) {
    const int16_t fill = lroundf((height - 2) * g.fraction);
    canvas.fillRect(cx - 1, bottom - 1 - fill, 3, fill, 0);
  }
  for (uint8_t i = 0; i < g.tickCount; i++)
    canvas.drawFastHLine(cx - 5, bottom - 1 - lroundf((height - 2) * g.ticks[i]), 3, 0);
}

// Black warning triangle with a white "!" centred on (cx, mid), `half` px wide
// each side, with a white halo that separates it from a rule or gauge.
void drawWarningMarker(int16_t cx, int16_t mid, int16_t half) {
  const int16_t apex = -half, base = half * 9 / 11;
  canvas.fillTriangle(cx - half - 1, mid + base + 1, cx + half + 1, mid + base + 1, cx,
                      mid + apex - 1, 1);
  canvas.fillTriangle(cx - half, mid + base, cx + half, mid + base, cx, mid + apex, 0);
  canvas.fillRect(cx - 1, mid - half * 4 / 11, 3, half * 5 / 11, 1);
  canvas.fillRect(cx - 1, mid + half * 5 / 11, 3, 2, 1);
}

// Strongest gust now or in a forecast bucket overlapping the next hour; NAN
// without a covered next hour.
static float nextHourGust(const Dashboard &data) {
  if (!OutdoorActivity::hasCoveredHour(data.outdoor)) return NAN;
  OutdoorActivity::Window window(data.weather.observedAt.c_str());
  float gust = data.weather.available ? data.weather.gustKmh : NAN;
  for (uint8_t i = 0; !data.hourly.stale && i < data.hourly.count; i++) {
    const HourForecast &hour = data.hourly.hours[i];
    if (window.bucketIndex(DataParse::minuteOf(hour.time.c_str())) >= 0 && isfinite(hour.gust))
      gust = isfinite(gust) ? fmaxf(gust, hour.gust) : hour.gust;
  }
  return gust;
}

// Gauges for next-hour rain chance and peak wind, current humidity, UV and AQI.
// Warnings use the same thresholds as the outlook and the alert bar.
enum MetricGauge : uint8_t { RainGauge, WindGauge, HumidityGauge, UvGauge, AirGauge };

static void metricGauges(const Dashboard &data, TileGauge (&out)[5]) {
  const bool covered = OutdoorActivity::hasCoveredHour(data.outdoor);
  const float gust = nextHourGust(data);
  const bool current = data.weather.available && !data.weather.stale;
  const float humidity = current ? static_cast<float>(data.weather.humidity) : NAN;
  const float uv = current ? data.weather.uvIndex : NAN;
  out[RainGauge] = linearGauge(covered ? data.outdoor.rainChance : NAN, 100, {40, 60},
                               covered && data.outdoor.rainChance >= 60);
  out[WindGauge] = linearGauge(covered ? data.outdoor.peakWind : NAN, 60, {30, 50},
                               covered && (data.outdoor.peakWind >= 30 ||
                                           (isfinite(gust) && gust >= Insights::STRONG_GUST_KMH)));
  out[HumidityGauge] = linearGauge(humidity, 100, {30, 60},
                                   current && (humidity <= 25 || data.weather.dewPointC >= 20));
  out[UvGauge] = linearGauge(uv, 11, {3, Insights::UV_HIGH, Insights::UV_VERY_HIGH},
                             isfinite(uv) && uv >= Insights::UV_HIGH);
  out[AirGauge] = aqiGauge(data.air.aqi);
}

struct OutdoorMetrics {
  String values[3], captions[3], direction;
  bool hasDirection;
};

static OutdoorMetrics outdoorMetrics(const Dashboard &data) {
  const auto &outlook = data.outdoor;
  const WeatherReport &weather = data.weather;
  const bool fresh = OutdoorActivity::hasCoveredHour(outlook);
  OutdoorMetrics m;
  m.hasDirection = fresh && weather.available;
  m.values[0] = fresh ? String(static_cast<int>(lroundf(outlook.rainChance))) + "%" : String("--");
  m.captions[0] = "rain";
  m.values[1] = fresh ? String(static_cast<int>(lroundf(outlook.peakWind))) : String("--");
  if (m.hasDirection) m.direction = String(" ") + DataParse::windDirectionName(weather.windDirection);
  m.captions[1] = weather.available && isfinite(weather.gustKmh) ?
      "gust " + String(static_cast<int>(lroundf(weather.gustKmh))) : String("wind km/h");
  m.values[2] = weather.available ? String(weather.humidity) + "%" : String("--");
  m.captions[2] = "humidity";
  return m;
}

// Next-hour rain chance, wind (speed, direction, gust) and current humidity, spread
// across the panel by their measured widths.
static void drawPanelMetrics(const Dashboard &data, int16_t left, int16_t right, int16_t top) {
  const auto &outlook = data.outdoor;
  const WeatherReport &weather = data.weather;
  OutdoorMetrics metrics = outdoorMetrics(data);
  String *values = metrics.values, *captions = metrics.captions;
  String &suffix = metrics.direction;

  int16_t widths[3], total = 0;
  auto measure = [&]() {
    total = 0;
    for (uint8_t i = 0; i < 3; i++) {
      const int16_t value = (i < 2 ? 28 : 0) + textWidth(values[i], &FreeSansBold18pt7b) +
                            (i == 1 && suffix.length() ? textWidth(suffix, &FreeSans12pt7b) : 0);
      widths[i] = max(value, textWidth(captions[i], &FreeSans12pt7b));
      total += widths[i];
    }
  };
  measure();
  // Each metric has a gauge in the gap before it, so the gaps keep at least
  // GAUGE_GAP px. The arrow still shows the direction when its name does not fit.
  constexpr int16_t GAUGE_GAP = 16;
  if (total + 2 * GAUGE_GAP > right - left && suffix.length()) {
    suffix = String();
    measure();
  }
  TileGauge gauges[5];
  metricGauges(data, gauges);
  const TileGauge *panelGauges[] = {&gauges[RainGauge], &gauges[WindGauge],
                                    &gauges[HumidityGauge]};
  const float gap = max(0.0f, (right - left - total) / 2.0f);
  float x = left;
  for (uint8_t i = 0; i < 3; i++) {
    const int16_t cell = lroundf(x);
    const int16_t gaugeX = cell - 10;
    if (i == 0 || gap >= GAUGE_GAP) {
      drawTileGauge(*panelGauges[i], gaugeX, top - 2, top + 50);
      if (panelGauges[i]->warn) drawWarningMarker(gaugeX, top - 9, 9);  // On the panel rule.
    }
    int16_t valueX = cell + 28;
    if (i == 0) drawMiniIcon(0, cell, top, 22);
    else if (i == 1 && metrics.hasDirection && outlook.peakWind >= 2)
      drawWindArrow(cell, top, weather.windDirection);
    else if (i == 1) drawMiniIcon(2, cell, top, 22);
    else valueX = cell;
    const int16_t after = drawText(values[i], valueX, top + 22, &FreeSansBold18pt7b);
    if (i == 1 && suffix.length()) drawText(suffix, after, top + 22, &FreeSans12pt7b);
    drawText(captions[i], cell, top + 48, &FreeSans12pt7b);
    x += widths[i] + gap;
  }
}

void drawOutdoorPanel(const Dashboard &data, bool expanded) {
  const char *title, *reason;
  outlookText(data, title, reason);
  const int16_t left = expanded ? 336 : PANEL_LEFT, top = expanded ? 70 : PANEL_TOP;
  const int16_t bottom = expanded ? 277 : PANEL_BOTTOM, padding = expanded ? 28 : 20;
  const int16_t inner = left + padding, right = W - 28 - padding;
  const int16_t headingY = top + (expanded ? 32 : 28);
  drawText("OUTSIDE, NEXT HOUR", inner, headingY, &FreeSansBold12pt7b);
  drawOutdoorIcon(data.outdoor.status, inner, top + (expanded ? 48 : 38), expanded ? 2.5f : 1);
  const int16_t titleX = inner + (expanded ? 132 : 58);
  const GFXfont *titleFont = expanded ? &FreeSansBold24pt7b : &FreeSansBold18pt7b;
  uint8_t titleSize = expanded ? 3 : 1;
  while (titleSize > 1 && textWidth(title, titleFont, titleSize) > right - titleX) titleSize--;
  if (textWidth(title, titleFont, titleSize) > right - titleX)
    titleFont = expanded ? &FreeSansBold18pt7b : &FreeSansBold12pt7b;
  drawText(title, titleX, top + (expanded ? 98 + capHeight(titleFont, titleSize) / 2 : 72),
           titleFont, Align::Left, titleSize);
  const GFXfont *reasonFont = textWidth(reason, &FreeSans12pt7b) <= right - inner ?
      &FreeSans12pt7b : &FreeSans9pt7b;
  drawText(reason, inner, top + (expanded ? 182 : 106), reasonFont);
  if (expanded && OutdoorActivity::hasCoveredHour(data.outdoor)) {
    OutdoorActivity::Window window(data.weather.observedAt.c_str());
    char range[12];
    OutdoorActivity::windowText(window.start, range);
    drawText(range, right, headingY, &FreeSans9pt7b, Align::Right);
  }
  if (!expanded) {
    canvas.drawFastHLine(inner, top + 116, right - inner, 0);
    drawPanelMetrics(data, inner, right, top + 125);
  }
  invertRoundRect(left, top, W - 28 - left, bottom - top, PANEL_RADIUS);
}

static Insights::Conditions insightConditions(const Dashboard &data) {
  using OutdoorActivity::Status;
  Insights::Conditions c;
  const OutdoorActivity::Outlook &outlook = data.outdoor;
  const WeatherReport &weather = data.weather;
  const HourlyReport &hourly = data.hourly;
  c.outlookKnown = OutdoorActivity::hasCoveredHour(outlook);
  if (!OutdoorActivity::tagRepeatsStatus(outlook.status, outlook.temperatureTag))
    c.temperatureTag = temperatureTagText(outlook.temperatureTag);
  c.storm = outlook.status == Status::Storm;
  c.wetNow = outlook.wetNow;
  c.dusty = outlook.dusty;
  c.dustKnown = outlook.dustKnown;
  if (hourly.available && hourly.count > 0) c.dust = hourly.hours[0].dust;
  c.wetBulb = weather.wetBulbC;
  c.visibilityM = weather.visibilityM;
  c.gust = weather.gustKmh;
  c.uvNow = weather.uvIndex;
  c.dewPoint = weather.dewPointC;
  c.humidity = weather.available ? weather.humidity : NAN;
  c.aqi = data.air.aqi;
  for (uint8_t i = 0; i < Insights::POLLEN_TYPES; i++) c.pollen[i] = data.air.pollen[i];
  if (hourly.available && !hourly.stale && hourly.count > 1) {
    float cape[FORECAST_HOURS], millimetres[FORECAST_HOURS];
    for (uint8_t i = 0; i < hourly.count; i++) {
      cape[i] = hourly.hours[i].cape;
      millimetres[i] = hourly.hours[i].precipitation;
    }
    c.capeMax = Insights::maximum(cape, min<uint8_t>(hourly.count, 7));  // Now to +6 h.
    c.rain24h = Insights::total(millimetres, hourly.count);
    c.rainNextHour = hourly.hours[1].precipitation;
    c.uvNext = hourly.hours[1].uv;
  }
  return c;
}

// Full-width row of warning pills by priority, with "+N" for those that do not fit.
// Warnings need a fresh next-hour outlook, like the panel. Returns the x after the
// row's content, or W when pills were hidden; draws only if `draw` is true. `none`
// is set when the outlook is fresh and there are no warnings; the row is then
// left empty so the tiles and cards below can grow into it.
int16_t drawAlertBar(const Dashboard &data, bool draw, bool *none,
                     int16_t top, bool tall) {
  if (none) *none = false;
  const int16_t height = tall ? 40 : ALERT_HEIGHT, icon = tall ? 30 : 28;
  auto message = [&](const char *text) {
    if (draw) drawText(text, 28, top + (tall ? 27 : 22), &FreeSans12pt7b);
    return static_cast<int16_t>(28 + textWidth(text, &FreeSans12pt7b));
  };
  if (!OutdoorActivity::hasCoveredHour(data.outdoor))
    return message("Warnings need fresh weather data");
  static Insights::Alerts alerts;
  Insights::alerts(insightConditions(data), alerts);
  if (alerts.count == 0) {
    if (none) *none = true;
    return 28;
  }
  auto pillWidth = [&](const String &label, bool withIcon = true) {
    return textWidth(label, &FreeSansBold12pt7b) + (tall ? 28 : 22) + (withIcon ? icon : 0);
  };
  int16_t widths[Insights::MAX_ALERTS];
  for (uint8_t i = 0; i < alerts.count; i++) widths[i] = pillWidth(alerts.text[i]);
  const uint8_t placed = Insights::fitRow(widths, alerts.count, W - 56, ALERT_GAP,
      [&](uint8_t hidden) { return pillWidth("+" + String(hidden), false); });
  int16_t x = 28;
  auto pill = [&](const String &label, int16_t width, bool withIcon) {
    if (draw) {
      canvas.fillRoundRect(x, top, width, height, tall ? 8 : 6, 0);
      int16_t textX = x + width / 2;
      if (withIcon) {
        // White warning triangle with a black "!", as on a road sign.
        const int16_t half = tall ? 12 : 11, cx = x + (tall ? 14 : 10) + half;
        const int16_t base = top + height - (tall ? 9 : 5), apex = top + (tall ? 8 : 4);
        canvas.fillTriangle(cx - half, base, cx + half, base, cx, apex, 1);
        canvas.fillRect(cx - 1, apex + (tall ? 7 : 8), 3, tall ? 9 : 6, 0);
        canvas.fillRect(cx - 1, base - (tall ? 5 : 5), 3, tall ? 3 : 3, 0);
        textX += icon / 2;
      }
      drawText(label, textX, top + (tall ? 28 : 21), &FreeSansBold12pt7b, Align::Center, 1, 1);
    }
    x += width + ALERT_GAP;
  };
  for (uint8_t i = 0; i < placed; i++) pill(alerts.text[i], widths[i], true);
  if (placed < alerts.count) {
    const String more = "+" + String(alerts.count - placed);
    pill(more, pillWidth(more, false), false);
    return W;
  }
  return x - ALERT_GAP;
}

// Index of the day whose sunshine and daylight are shown: tomorrow after sunset.
uint8_t sunDayIndex(const WeatherReport &weather) {
  const int64_t observed = DataParse::minuteOf(weather.observedAt.substring(0, 16).c_str());
  return Insights::sunshineTomorrow(observed, weather.sun[0].available() ? weather.sun[0].set : -1,
                                    weather.isDay) ? 1 : 0;
}

static constexpr int16_t DAY_EVENT_ICON = 20, POSTER_EVENT_ICON = 26, EVENT_ICON_GAP = 6;

// Icons for up to two of a forecast day's events, one per event even when two
// share an icon; returns their count.
static uint8_t dayEventIcons(const Calendar::Events &events, const ForecastDay &day,
                             Calendar::Icon *icons) {
  if (day.date.length() < 10) return 0;
  char date[Calendar::DATE];
  day.date.substring(0, 10).toCharArray(date, sizeof(date));
  Calendar::Event found[2];
  const uint8_t total = Calendar::eventsOn(events, date, found, 2);
  uint8_t count = 0;
  for (uint8_t i = 0; i < total; i++)
    if (found[i].icon != Calendar::Icon::None) icons[count++] = found[i].icon;
  return count;
}

// A column of event icons at a card's right edge, the first at the bottom and a
// second stacked above it.
static void drawCardEventIcons(const Calendar::Icon *icons, uint8_t count, int16_t right,
                               int16_t bottom, int16_t size) {
  for (uint8_t i = 0; i < count; i++)
    drawSmallEventIcon(icons[i], right - size, bottom - size - i * (size + 2), size);
}

static int16_t eventColumn(uint8_t icons, int16_t size) {
  return icons ? EVENT_ICON_GAP + size : 0;
}

static int16_t dayCardWidth(const ForecastDay &day) {
  int16_t line1 = textWidth(weekdayName(day.date), &FreeSansBold12pt7b);
  if (day.rainChance >= 0)
    line1 += 8 + 15 + textWidth(String(day.rainChance) + "%", &FreeSans12pt7b);
  const int16_t line2 =
      textWidth(String(static_cast<long>(lroundf(day.highC))), &FreeSansBold12pt7b) + 9 + 3 +
      textWidth("/", &FreeSans12pt7b) + 3 +
      textWidth(String(static_cast<long>(lroundf(day.lowC))), &FreeSans12pt7b) + 9;
  return DAY_ICON + max(line1, line2);
}

// The next two days as two-line cards at the right, with a column of event icons
// on days that have events; returns their left edge.
int16_t drawDayCards(const WeatherReport &weather, const Calendar::Events &events,
                     int16_t top) {
  int16_t widths[DISPLAYED_DAYS], total = DAY_GAP * (DISPLAYED_DAYS - 1);
  Calendar::Icon icons[DISPLAYED_DAYS][2];
  uint8_t iconCounts[DISPLAYED_DAYS];
  for (uint8_t i = 0; i < DISPLAYED_DAYS; i++) {
    iconCounts[i] = dayEventIcons(events, weather.forecast[i + 1], icons[i]);
    widths[i] = dayCardWidth(weather.forecast[i + 1]) + eventColumn(iconCounts[i], DAY_EVENT_ICON);
    total += widths[i];
  }
  int16_t x = W - 28 - total;
  const int16_t left = x;
  for (uint8_t i = 0; i < DISPLAYED_DAYS; i++) {
    const ForecastDay &day = weather.forecast[i + 1];
    if (i) canvas.drawFastVLine(x - DAY_GAP / 2, top + 4, 44, 0);
    drawWeatherIcon(day.weatherCode, true, x - 2, top + 10, DAY_ICON);
    drawCardEventIcons(icons[i], iconCounts[i], x + widths[i], top + 48, DAY_EVENT_ICON);
    const int16_t textX = x + DAY_ICON;
    const int16_t right = x + widths[i] - eventColumn(iconCounts[i], DAY_EVENT_ICON);
    drawText(weekdayName(day.date), textX, top + 21, &FreeSansBold12pt7b);
    if (day.rainChance >= 0) {
      const String chance = String(day.rainChance) + "%";
      drawText(chance, right, top + 21, &FreeSans12pt7b, Align::Right);
      drawMiniIcon(0, right - textWidth(chance, &FreeSans12pt7b) - 15, top + 7, 12);
    }
    int16_t after = drawTemperature(day.highC, textX, top + 45, &FreeSansBold12pt7b,
                                    Align::Left, 1, 3);
    after = drawText("/", after + 3, top + 45, &FreeSans12pt7b);
    drawTemperature(day.lowC, after + 3, top + 45, &FreeSans12pt7b, Align::Left, 1, 3);
    x += widths[i] + DAY_GAP;
  }
  return left;
}

static int16_t posterWidth(const ForecastDay &day) {
  int16_t line1 = textWidth(weekdayName(day.date), &FreeSansBold18pt7b);
  if (day.rainChance >= 0)
    line1 += 12 + 16 + textWidth(String(day.rainChance) + "%", &FreeSansBold12pt7b);
  const int16_t temperatures =
      max(textWidth(String(static_cast<long>(lroundf(day.highC))), &FreeSansBold18pt7b),
          textWidth(String(static_cast<long>(lroundf(day.lowC))), &FreeSansBold12pt7b)) + 12;
  return max<int16_t>(line1, 54 + temperatures);
}

static int16_t posterCardWidth(const WeatherReport &weather, const Calendar::Events &events,
                               uint8_t i, Calendar::Icon *icons, uint8_t &iconCount) {
  iconCount = dayEventIcons(events, weather.forecast[i + 1], icons);
  return posterWidth(weather.forecast[i + 1]) + eventColumn(iconCount, POSTER_EVENT_ICON);
}

int16_t posterLeft(const WeatherReport &weather, const Calendar::Events &events) {
  int16_t total = POSTER_GAP * (DISPLAYED_DAYS - 1);
  for (uint8_t i = 0; i < DISPLAYED_DAYS; i++) {
    Calendar::Icon icons[2];
    uint8_t count;
    total += posterCardWidth(weather, events, i, icons, count);
  }
  return W - 28 - total;
}

int16_t drawPosterCards(const WeatherReport &weather, const Calendar::Events &events,
                        int16_t top, int16_t bottom) {
  int16_t x = posterLeft(weather, events);
  const int16_t left = x;
  for (uint8_t i = 0; i < DISPLAYED_DAYS; i++) {
    const ForecastDay &day = weather.forecast[i + 1];
    Calendar::Icon icons[2];
    uint8_t iconCount;
    const int16_t width = posterCardWidth(weather, events, i, icons, iconCount);
    drawCardEventIcons(icons, iconCount, x + width, top + 86, POSTER_EVENT_ICON);
    const int16_t right = x + width - eventColumn(iconCount, POSTER_EVENT_ICON);
    if (i) canvas.drawFastVLine(x - POSTER_GAP / 2, top + 6, bottom - top - 10, 0);
    drawText(weekdayName(day.date), x, top + 24, &FreeSansBold18pt7b);
    if (day.rainChance >= 0) {
      const String chance = String(day.rainChance) + "%";
      drawText(chance, right, top + 24, &FreeSansBold12pt7b, Align::Right);
      drawMiniIcon(0, right - textWidth(chance, &FreeSansBold12pt7b) - 17, top + 7, 14);
    }
    drawWeatherIcon(day.weatherCode, true, x - 2, top + 33, 50);
    drawTemperature(day.highC, x + 56, top + 58, &FreeSansBold18pt7b, Align::Left, 1, 4);
    drawTemperature(day.lowC, x + 56, top + 82, &FreeSansBold12pt7b, Align::Left, 1, 3);
    x += width + POSTER_GAP;
  }
  return left;
}

enum class TileKind : uint8_t { Uv, Sun, Air };

struct Tile {
  TileKind kind;
  String value, caption;
  TileGauge gauge;
};

// Draws a tile's gauge centred on `cx` and, for a warning, a marker on its top.
static void drawBandGauge(const TileGauge &g, int16_t cx, int16_t top, int16_t bottom) {
  drawTileGauge(g, cx, top, bottom);
  if (g.warn) drawWarningMarker(cx, top, 9);
}

static void drawTileIcon(TileKind kind, int16_t x, int16_t y, bool large) {
  if (kind == TileKind::Uv) {
    if (large) drawWeatherIcon(WeatherCodes::Family::Clear, true, x - 2, y - 2, 32);
    else drawWeatherIcon(WeatherCodes::Family::Clear, true, x - 1, y - 1, 26);
  } else if (kind == TileKind::Sun) {
    drawSolarEvent(SolarEvent::Sunrise, x + (large ? 4 : 0), y + (large ? 6 : 2));
  } else {
    drawGauge(x + (large ? 4 : 0), y + (large ? 2 : -1));
  }
}

struct WeatherTileReadings {
  int uvPeakHour = -1, airTrendHour = -1;
  float uvPeak = NAN, airNow = NAN, airTrend = NAN;
};

static WeatherTileReadings weatherTileReadings(const Dashboard &data, bool todayOnly = false) {
  WeatherTileReadings readings;
  readings.airNow = data.air.aqi;
  const auto &hourly = data.hourly;
  if (!hourly.available || hourly.stale) return readings;
  float uv[FORECAST_HOURS], aqi[FORECAST_HOURS];
  const String today = todayOnly ? data.weather.observedAt.substring(0, 10) : String();
  for (uint8_t i = 0; i < hourly.count; i++) {
    const auto &hour = hourly.hours[i];
    const bool inDay = today.length() && hour.time.startsWith(today) &&
                       strcmp(hour.time.c_str(), data.weather.observedAt.c_str()) >= 0;
    uv[i] = !todayOnly || inDay ? hour.uv : NAN;
    aqi[i] = hour.aqi;
  }
  readings.uvPeakHour = Insights::peakIndex(uv, hourly.count);
  if (readings.uvPeakHour >= 0) readings.uvPeak = uv[readings.uvPeakHour];
  readings.airTrendHour = Insights::aqiTrendIndex(readings.airNow, aqi, hourly.count);
  if (readings.airTrendHour > 0) readings.airTrend = aqi[readings.airTrendHour];
  return readings;
}

// "<prefix>11:00" today; "Sat 11:00" on a later day, keeping the prefix only if
// `verbose`, or just "Sat" when `terse`.
static String tileTime(const WeatherReport &weather, const String &time, const char *prefix,
                       bool verbose, bool terse = false) {
  const String clock = time.substring(11, 16);
  if (!weather.available || !weather.observedAt.length() ||
      time.startsWith(weather.observedAt.substring(0, 10)))
    return prefix + clock;
  if (terse) return weekdayName(time);
  return (verbose ? String(prefix) : String()) + weekdayName(time) + " " + clock;
}

static int16_t drawTallTileValue(TileKind kind, const String &value, int16_t x, int16_t baseline) {
  drawTileIcon(kind, x, baseline - 26, true);
  return drawText(value, x + 38, baseline, &FreeSansBold18pt7b);
}

static void drawTileDetail(const String &detail, int16_t x, int16_t baseline,
                           bool airTrend, bool airRising) {
  if (airTrend) {
    drawTrendTriangle(x, baseline - 7, airRising);
    x += 17;
  }
  drawText(detail, x, baseline, &FreeSans12pt7b);
}

// The hourly buckets (timestamped at their end) holding the current hour and
// the one after it, which contains or starts at the end of the next 60 minutes.
struct NextHourBuckets {
  const HourForecast *now = nullptr, *later = nullptr;
};

static NextHourBuckets nextHourBuckets(const Dashboard &data) {
  NextHourBuckets b;
  const HourlyReport &hourly = data.hourly;
  if (!hourly.available || hourly.stale || data.weather.stale ||
      !OutdoorActivity::hasCoveredHour(data.outdoor)) return b;
  const int64_t start = DataParse::minuteOf(data.weather.observedAt.c_str());
  if (start < 0) return b;
  const int64_t nowEnd = start - start % 60 + 60;
  for (uint8_t i = 0; i < hourly.count; i++) {
    const int64_t end = DataParse::minuteOf(hourly.hours[i].time.c_str());
    if (end == nowEnd) b.now = &hourly.hours[i];
    else if (end == nowEnd + 60) b.later = &hourly.hours[i];
  }
  if (!b.now || !b.later) return {};
  return b;
}

// "Later 40%" with an arrow when the value rises or falls by `threshold`, in
// the bold 12 pt font, or 9 pt if that is too wide.
static void drawLaterLine(const String &value, float now, float later, float threshold,
                          int16_t x, int16_t baseline, int16_t width) {
  const String text = "Later " + value;
  const Insights::Trend t = Insights::trend(now, later, threshold);
  const int16_t arrow = t == Insights::Trend::Steady ? 0 : 18;
  const GFXfont *font = &FreeSansBold12pt7b;
  if (textWidth(text, font) + arrow > width) font = &FreeSansBold9pt7b;
  if (textWidth(text, font) + arrow > width) return;
  const int16_t end = drawText(text, x, baseline, font);
  if (arrow) drawTrendTriangle(end + 6, baseline - (font == &FreeSansBold12pt7b ? 8 : 6),
                               t == Insights::Trend::Up);
}

void drawOutsideTiles(const Dashboard &data) {
  constexpr int16_t left = 28, right = W - 28, top = 365, bottom = H - 8, rule = 343;
  constexpr int16_t cell = (right - left) / 5, textWidthLimit = cell - 14;
  const OutdoorMetrics metrics = outdoorMetrics(data);
  const auto readings = weatherTileReadings(data, true);
  const NextHourBuckets buckets = nextHourBuckets(data);
  const float uv = data.weather.uvIndex;
  const bool covered = OutdoorActivity::hasCoveredHour(data.outdoor);
  const float gust = nextHourGust(data);
  TileGauge gauges[5];
  metricGauges(data, gauges);
  const String labels[] = {"Rain chance", "Wind km/h", "Humidity", "UV now", "US AQI"};
  String values[] = {
      metrics.values[0], metrics.values[1], metrics.values[2],
      isfinite(uv) ? String(lroundf(uv)) : String("--"),
      isfinite(readings.airNow) ? String(lroundf(readings.airNow)) : String("--")};
  const auto fitText = [&](const String &text, int16_t x, int16_t baseline,
                           const GFXfont *preferred, const GFXfont *small) {
    const GFXfont *font = textWidth(text, preferred) <= textWidthLimit ? preferred : small;
    if (textWidth(text, font) <= textWidthLimit) drawText(text, x, baseline, font);
  };
  for (uint8_t i = 0; i < 5; i++) {
    const int16_t x = left + i * cell;
    if (gauges[i].warn) {
      // A light dotted background and a thick stretch of the rule tie the
      // warning marker to this tile.
      for (int16_t py = rule + 4; py < bottom; py += 2)
        for (int16_t px = x - 5 + (py / 2 % 2) * 2; px < x + cell - 14; px += 4)
          canvas.drawPixel(px, py, 0);
      canvas.fillRect(x - 9, rule - 1, cell - 2, 4, 0);
    }
    // The gauge replaces the divider at the tile's left edge.
    drawTileGauge(gauges[i], x - 9, top - 4, bottom);
    if (gauges[i].warn) drawWarningMarker(x + cell - 30, rule + 1);
    fitText(labels[i], x, top + 14, &FreeSansBold9pt7b, &FreeSans9pt7b);
    int16_t valueX = x;
    if (i == 0) {
      drawMiniIcon(0, x, top + 27, 18);
      valueX += 23;
    } else if (i == 1) {
      if (metrics.hasDirection && data.outdoor.peakWind >= 2)
        drawWindArrow(x, top + 27, data.weather.windDirection, 18);
      else drawMiniIcon(2, x, top + 27, 18);
      valueX += 23;
      values[i] += metrics.direction;
    } else if (i == 3 || i == 4) {
      drawTileIcon(i == 3 ? TileKind::Uv : TileKind::Air, x, top + 24, false);
      valueX += 32;
    }
    const GFXfont *font = &FreeSansBold18pt7b;
    if (textWidth(values[i], font) > left + (i + 1) * cell - 12 - valueX)
      font = &FreeSansBold12pt7b;
    drawText(values[i], valueX, top + 51, font);
  }
  // Detail lines under the values: 12 pt, falling back to 9 pt if too wide.
  constexpr int16_t line1 = top + 80, line2 = top + 106, line3 = top + 132;
  const auto detail = [&](const String &text, uint8_t column, int16_t baseline) {
    fitText(text, left + column * cell, baseline, &FreeSans12pt7b, &FreeSans9pt7b);
  };
  detail("Next hour", 0, line1);
  detail(covered ? String("Next hour") :
         data.weather.available && isfinite(data.weather.gustKmh) ?
             "Gust " + String(lroundf(data.weather.gustKmh)) : String(), 1, line1);
  if (buckets.now) {
    const HourForecast &now = *buckets.now, &later = *buckets.later;
    if (now.hasRain && later.hasRain)
      drawLaterLine(String(lroundf(later.rain)) + "%", now.rain, later.rain,
                    Insights::CHANCE_TREND_POINTS, left, line2, textWidthLimit);
    Insights::Trend heavier;
    if (const char *intensity = Insights::rainIntensity(now.precipitation, later.precipitation,
                                                        heavier))
      detail(intensity, 0, line3);
    if (now.hasWind && later.hasWind)
      drawLaterLine(String(lroundf(later.wind)), now.wind, later.wind,
                    Insights::WIND_TREND_KMH, left + cell, line2, textWidthLimit);
  }
  if (isfinite(gust)) detail("Gusts " + String(lroundf(gust)), 1, line3);
  detail("Current", 2, line1);
  detail(Insights::uvCategory(uv), 3, line1);
  detail(Insights::aqiCategory(readings.airNow), 4, line1);
  if (readings.uvPeakHour >= 0) {
    const String hour = String(data.hourly.hours[readings.uvPeakHour].time.substring(11, 13).toInt());
    detail(readings.uvPeak >= 1 ? "Peak " + String(lroundf(readings.uvPeak)) + " at " + hour :
                                  String("Peak <1"), 3, line2);
  }
  if (readings.airTrendHour > 0) {
    const String &time = data.hourly.hours[readings.airTrendHour].time;
    const int16_t x = left + 4 * cell;
    const String text = String(lroundf(readings.airTrend)) + " " +
                        tileTime(data.weather, time, "at ", false, true);
    const GFXfont *font = textWidth(text, &FreeSans12pt7b) <= textWidthLimit - 17 ? &FreeSans12pt7b :
                                                                           &FreeSans9pt7b;
    if (textWidth(text, font) <= textWidthLimit - 17) {
      drawTrendTriangle(x, line2 - (font == &FreeSans12pt7b ? 8 : 7),
                        readings.airTrend > readings.airNow);
      drawText(text, x + 17, line2, font);
    }
  }
}

// Tall tiles take the alert row too: a large value, then the category and a
// detail line, spread over left..right at least `gap` apart, each with its gauge
// 8 px to its left. Returns false, drawing nothing, if they do not fit.
static bool drawTallTiles(const Tile *tiles, const String *categories, const String *details,
                          uint8_t count, bool airTrend, bool airRising, int16_t left,
                          int16_t right, int16_t gap = 18) {
  constexpr int16_t top = ALERT_TOP;
  int16_t widths[3], total = gap * (count - 1);
  for (uint8_t i = 0; i < count; i++) {
    const int16_t detail = (tiles[i].kind == TileKind::Air && airTrend ? 17 : 0) +
                           textWidth(details[i], &FreeSans12pt7b);
    widths[i] = max(max<int16_t>(38 + textWidth(tiles[i].value, &FreeSansBold18pt7b),
                                 textWidth(categories[i], &FreeSans12pt7b)), detail);
    total += widths[i];
  }
  if (count == 0 || total > right - left) return false;
  // Spare width widens the gaps, keeping each divider centred between tiles.
  const float spread = count > 1 ? static_cast<float>(right - left - total) / (count - 1) : 0;
  float x = left;
  for (uint8_t i = 0; i < count; i++) {
    const int16_t ix = lroundf(x);
    drawTallTileValue(tiles[i].kind, tiles[i].value, ix, top + 32);
    drawText(categories[i], ix, top + 60, &FreeSans12pt7b);
    drawTileDetail(details[i], ix, top + 84, tiles[i].kind == TileKind::Air && airTrend, airRising);
    drawBandGauge(tiles[i].gauge, ix - 8, top + 6, top + 84);
    x += widths[i] + gap + spread;
  }
  return true;
}

// UV peak, sunshine and air-quality tiles at the left, the next two days at the right:
// tall poster cards from the alert row down when `tall`, else two-line cards. Tiles
// grow into the alert row where its content (ending at `alertEnd`) leaves room; with
// `noWarnings` they may replace that row. Returns whether they replaced it.
bool drawBand(const Dashboard &data, int16_t top, bool tall, int16_t alertEnd,
              bool noWarnings) {
  const WeatherReport &weather = data.weather;
  const HourlyReport &hourly = data.hourly;
  int16_t limit = W - 28;
  if (weather.available && tall) {
    const int16_t bottom = top + 52;
    limit = drawPosterCards(weather, data.events, ALERT_TOP, bottom) - 21;
    canvas.drawFastVLine(limit + 9, ALERT_TOP + 2, bottom - ALERT_TOP - 4, 0);
    canvas.drawFastVLine(limit + 12, ALERT_TOP + 2, bottom - ALERT_TOP - 4, 0);
  } else if (weather.available) {
    limit = drawDayCards(weather, data.events, top) - 18;
  }

  // Peak and trend times would refer to past hours if the hourly forecast is stale.
  const auto readings = weatherTileReadings(data);
  const int uvPeak = readings.uvPeakHour;
  const uint8_t sunDay = sunDayIndex(weather);
  const float sunshine = weather.available ? weather.forecast[sunDay].sunshineS : NAN;
  const float airNow = readings.airNow;
  const int trend = readings.airTrendHour;
  const String trendValue = trend > 0 ? String(static_cast<int>(lroundf(readings.airTrend))) : String();
  auto when = [&](int index, const char *prefix, bool verbose, bool terse = false) -> String {
    return tileTime(weather, hourly.hours[index].time, prefix, verbose, terse);
  };
  // The day's UV peak, sunshine as a share of daylight and current AQI.
  const float daylight = weather.available ? weather.forecast[sunDay].daylightS : NAN;
  const TileGauge uvGauge = linearGauge(
      readings.uvPeak, 11, {3, Insights::UV_HIGH, Insights::UV_VERY_HIGH},
      readings.uvPeak >= Insights::UV_HIGH);
  const TileGauge sunGauge =
      linearGauge(daylight > 0 ? sunshine : NAN, daylight, {0.5f * daylight}, false);
  const TileGauge airGauge = aqiGauge(airNow);

  Tile tallTiles[3];
  String categories[3], details[3];
  uint8_t tallCount = 0;
  // `shortValue` moves the "UV"/"AQI" label from the large value to the
  // category line ("106" over "poor air") so tall tiles fit in less width.
  auto buildTall = [&](bool verbose, bool terse = false, bool shortValue = false) {
    tallCount = 0;
    if (uvPeak >= 0) {
      const bool peak = readings.uvPeak >= 1;
      const String level = String(static_cast<int>(lroundf(readings.uvPeak)));
      categories[tallCount] = peak ? String(Insights::uvCategory(readings.uvPeak)) : String("low all day");
      if (shortValue) categories[tallCount] = peak ? categories[tallCount] + " UV" : "low UV";
      details[tallCount] = peak ? when(uvPeak, "peak ", verbose, terse) : String();
      tallTiles[tallCount++] = {TileKind::Uv, shortValue ? level : "UV " + level, "", uvGauge};
    }
    if (isfinite(sunshine)) {
      categories[tallCount] = "sunshine";
      details[tallCount] = sunDay ? "tomorrow" : "today";
      tallTiles[tallCount++] = {TileKind::Sun, String(sunshine / 3600, 1) + " h", "", sunGauge};
    }
    if (isfinite(airNow)) {
      const String index = String(static_cast<int>(lroundf(airNow)));
      categories[tallCount] = Insights::aqiCategory(airNow);
      if (shortValue) categories[tallCount] += " air";
      details[tallCount] =
          trend > 0 ? trendValue + " " + when(trend, "at ", verbose, terse) : String();
      tallTiles[tallCount++] = {TileKind::Air, shortValue ? index : "AQI " + index, "", airGauge};
    }
  };
  const bool airRising = trend > 0 && readings.airTrend > airNow;

  Tile tiles[3];
  int16_t widths[3];
  uint8_t count = 0;
  // Fills the compact tiles at `compact` level; returns their width with minimum gaps.
  auto buildCompact = [&](uint8_t compact) -> int16_t {
    count = 0;
    if (uvPeak >= 0)
      tiles[count++] = {TileKind::Uv, "UV " + String(static_cast<int>(lroundf(readings.uvPeak))),
                        readings.uvPeak >= 1 ? when(uvPeak, "at ", false) : String("low all day"),
                        uvGauge};
    if (isfinite(sunshine) && compact < 3)
      tiles[count++] = {TileKind::Sun, String(sunshine / 3600, 1) + (compact ? " h" : " h sun"),
                        sunDay ? "tomorrow" : "today", sunGauge};
    if (isfinite(airNow))
      tiles[count++] = {TileKind::Air, "AQI " + String(static_cast<int>(lroundf(airNow))),
                        Insights::aqiCategory(airNow), airGauge};
    int16_t total = 16 * max(0, count - 1);
    for (uint8_t i = 0; i < count; i++) {
      int16_t value = textWidth(tiles[i].value, &FreeSansBold12pt7b);
      if (tiles[i].kind == TileKind::Air && trend > 0)
        value += 8 + 14 + (compact >= 2 ? 0 : 4 + textWidth(trendValue, &FreeSansBold12pt7b));
      widths[i] = 32 + max(value, textWidth(tiles[i].caption, &FreeSans12pt7b));
      total += widths[i];
    }
    return total;
  };
  // Draws the first `n` compact tiles spread over 28..right.
  auto drawCompact = [&](uint8_t compact, uint8_t n, int16_t right) {
    int16_t sum = 0;
    for (uint8_t i = 0; i < n; i++) sum += widths[i];
    const float gap = n > 1 ? (right - 28 - sum) / float(n - 1) : 0;
    float x = 28;
    for (uint8_t i = 0; i < n; i++) {
      const int16_t ix = lroundf(x);
      const Tile &tile = tiles[i];
      drawTileIcon(tile.kind, ix, top + 4, false);
      const int16_t after = drawText(tile.value, ix + 32, top + 21, &FreeSansBold12pt7b);
      if (tile.kind == TileKind::Air && trend > 0) {
        drawTrendTriangle(after + 8, top + 14, airRising);
        if (compact < 2) drawText(trendValue, after + 26, top + 21, &FreeSansBold12pt7b);
      }
      drawText(tile.caption, ix + 32, top + 45, &FreeSans12pt7b);
      drawBandGauge(tile.gauge, ix - 8, top + 4, top + 46);
      x += widths[i] + gap;
    }
  };
  // Double rule before two-line day cards, from the alert row when a tall tile is beside it.
  auto cardRule = [&](bool fromAlertRow) {
    if (!weather.available || tall) return;
    const int16_t from = fromAlertRow ? ALERT_TOP + 2 : top + 2;
    canvas.drawFastVLine(limit + 9, from, top + 48 - from, 0);
    canvas.drawFastVLine(limit + 12, from, top + 48 - from, 0);
  };

  // With no warnings, all tiles may grow into the empty alert row; as last
  // resorts later-day times shorten to the weekday, then values drop their label.
  for (uint8_t attempt = 0; attempt < 8 && noWarnings; attempt++) {
    buildTall(attempt % 2 == 0, attempt >= 4, attempt >= 6);
    if (drawTallTiles(tallTiles, categories, details, tallCount, trend > 0, airRising, 28,
                      limit - 3, attempt < 2 || attempt == 4 || attempt == 6 ? 18 : 14)) {
      cardRule(true);
      return true;
    }
  }
  // Otherwise, like the day cards, tiles right of the alert row's content grow into
  // it; the others stay compact at the left. The most tall tiles that fit win,
  // with gaps narrowed from 18 to 14 px and then short values if that is what it takes.
  for (uint8_t compactTiles = 1; compactTiles < 3 && alertEnd < limit; compactTiles++)
    for (bool shortValue : {false, true})
      for (uint8_t attempt = 0; attempt < 6; attempt++) {
        const int16_t gap = attempt < 3 ? 18 : 14;
        const uint8_t compact = attempt % 3;
        // Detail levels: verbose, normal, then later-day times shortened to the weekday.
        for (uint8_t detail = 0; detail < 3; detail++) {
          buildTall(detail == 0, detail == 2, shortValue);
          buildCompact(compact);
          if (count != tallCount || compactTiles >= count) continue;
          int16_t used = 16 * (compactTiles - 1);
          for (uint8_t i = 0; i < compactTiles; i++) used += widths[i];
          const int16_t split =
              max<int16_t>(28 + used + gap, alertEnd + 12 + POSTER_ALERT_SPACE);
          if (!drawTallTiles(tallTiles + compactTiles, categories + compactTiles,
                             details + compactTiles, count - compactTiles, trend > 0,
                             airRising, split, limit - 3, gap))
            continue;
          drawCompact(compact, compactTiles, split - gap);
          cardRule(true);
          return false;
        }
      }
  for (uint8_t compact = 0; compact <= 3; compact++) {
    if (buildCompact(compact) <= limit - 28) {
      drawCompact(compact, count, limit);
      break;
    }
  }
  cardRule(false);
  return false;
}
