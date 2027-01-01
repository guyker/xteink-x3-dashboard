// Parts of the weather screens: the outside panel, alert bar, day and poster
// cards, condition tiles and the middle band.
#include "weather_screens.h"

#include "calendar_events.h"
#include "data_parse.h"
#include "fonts.h"
#include "hourly_view.h"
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
    case Status::Go:
      title = "Go";
      reason = data.air.aqi > Insights::AQI_UNHEALTHY ? "Weather OK; unhealthy air" :
               data.air.aqi > Insights::AQI_POOR ? "Weather OK; poor air" : "Weather looks good";
      break;
    case Status::Layer: title = "Bring a layer"; reason = "Cool within the hour"; break;
    case Status::Rain:
      title = "Rain likely";
      if (outlook.wetNow) reason = "Wet conditions now";
      else if (outlook.rainChance < 60) reason = "Forecast within the hour";
      else reason = "Likely within the hour";
      break;
    case Status::Wind: title = "Windy"; reason = "Strong wind this hour"; break;
    case Status::Heat: title = "Go later"; reason = "Hot within the hour"; break;
    case Status::Storm: title = "Stay in"; reason = "Thunderstorms near"; break;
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
}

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
  for (uint8_t i = 0; i < hourly.dayCount(); i++) {
    const int64_t end = DataParse::minuteOf(hourly.hours[i].time.c_str());
    if (end == nowEnd) b.now = &hourly.hours[i];
    else if (end == nowEnd + 60) b.later = &hourly.hours[i];
  }
  if (!b.now || !b.later) return {};
  return b;
}

// A metric's level for its tile gauge: `fraction` 0..1 (NAN if
// unknown), threshold ticks as fractions and whether it warrants a warning,
// or a severe one (which implies `warn`).
struct TileGauge {
  float fraction = NAN;
  float ticks[5] = {};
  uint8_t tickCount = 0;
  bool warn = false, severe = false;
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

static void fillOctagon(int16_t cx, int16_t cy, int16_t r, uint16_t ink) {
  const int16_t c = (r * 5 + 6) / 12;  // Half a side: r * tan(22.5 degrees), rounded.
  canvas.fillRect(cx - r, cy - c, 2 * r + 1, 2 * c + 1, ink);
  canvas.fillRect(cx - c, cy - r, 2 * c + 1, 2 * r + 1, ink);
  for (int16_t sx : {-1, 1})
    for (int16_t sy : {-1, 1})
      canvas.fillTriangle(cx + sx * c, cy + sy * r, cx + sx * r, cy + sy * c, cx + sx * c,
                          cy + sy * c, ink);
}

// Severe sign: an `ink` octagon with a "!" in the other colour, centred on
// (cx, mid), `half` px wide each side, with a halo in the other colour.
void drawSevereMarker(int16_t cx, int16_t mid, int16_t half, uint16_t ink) {
  fillOctagon(cx, mid, half + 1, !ink);
  fillOctagon(cx, mid, half, ink);
  canvas.fillRect(cx - 1, mid - half * 6 / 11, 3, half * 7 / 11, !ink);
  canvas.fillRect(cx - 1, mid + half * 3 / 11, 3, max<int16_t>(2, half * 3 / 11), !ink);
}

// The warning triangle or, for a severe level, the octagon.
static void drawLevelMarker(bool severe, int16_t cx, int16_t mid, int16_t half) {
  if (severe) drawSevereMarker(cx, mid, half, 0);
  else drawWarningMarker(cx, mid, half);
}

// Light dotted fill (one pixel in eight) for a warning's background.
void fillDots(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
  for (int16_t py = y0; py < y1; py += 2)
    for (int16_t px = x0 + (py / 2 % 2) * 2; px < x1; px += 4) canvas.drawPixel(px, py, 0);
}

// Strongest gust now or in a forecast bucket overlapping the next hour; NAN
// without a covered next hour.
static float nextHourGust(const Dashboard &data) {
  if (!OutdoorActivity::hasCoveredHour(data.outdoor)) return NAN;
  OutdoorActivity::Window window(data.weather.observedAt.c_str());
  float gust = data.weather.available ? data.weather.gustKmh : NAN;
  for (uint8_t i = 0; !data.hourly.stale && i < data.hourly.dayCount(); i++) {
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
                                   current && (humidity <= Insights::DRY_HUMIDITY ||
                                               data.weather.dewPointC >= Insights::MUGGY_DEW_POINT_C));
  out[UvGauge] = linearGauge(uv, 11, {3, Insights::UV_HIGH, Insights::UV_VERY_HIGH},
                             isfinite(uv) && uv >= Insights::UV_HIGH);
  out[AirGauge] = aqiGauge(data.air.aqi);

  // Severe: a downpour or storm, damaging gusts, heat stress, very high UV, unhealthy air.
  const NextHourBuckets buckets = nextHourBuckets(data);
  float rainMm = 0;
  for (const HourForecast *hour : {buckets.now, buckets.later})
    if (hour && isfinite(hour->precipitation)) rainMm = fmaxf(rainMm, hour->precipitation);
  out[RainGauge].severe = covered && (rainMm >= Insights::DOWNPOUR_MM ||
                                      data.outdoor.status == OutdoorActivity::Status::Storm);
  out[WindGauge].severe = covered && (data.outdoor.peakWind >= Insights::STRONG_GUST_KMH ||
                                      (isfinite(gust) && gust >= Insights::STRONG_GUST_KMH));
  out[HumidityGauge].severe = current && data.weather.wetBulbC >= 26;
  out[UvGauge].severe = isfinite(uv) && uv >= Insights::UV_VERY_HIGH;
  out[AirGauge].severe = data.air.aqi > Insights::AQI_UNHEALTHY;
  for (TileGauge &g : out) g.warn |= g.severe;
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

  TileGauge gauges[5];
  metricGauges(data, gauges);
  const TileGauge *panelGauges[] = {&gauges[RainGauge], &gauges[WindGauge],
                                    &gauges[HumidityGauge]};
  // A warned metric's sign sits inside it at the top right, after the value,
  // so the value line is measured with room for it.
  int16_t widths[3], total = 0, markHalf = 7;
  auto measure = [&]() {
    total = 0;
    for (uint8_t i = 0; i < 3; i++) {
      const int16_t value = (i < 2 ? 28 : 0) + textWidth(values[i], &FreeSansBold18pt7b) +
                            (i == 1 && suffix.length() ? textWidth(suffix, &FreeSans12pt7b) : 0) +
                            (panelGauges[i]->warn ? 2 * markHalf + 3 : 0);
      widths[i] = max(value, textWidth(captions[i], &FreeSans12pt7b));
      total += widths[i];
    }
  };
  measure();
  // Each metric has a gauge in the gap before it, so the gaps keep at least
  // GAUGE_GAP px. The arrow still shows the direction when its name does not
  // fit, then the signs get smaller.
  constexpr int16_t GAUGE_GAP = 18;
  if (total + 2 * GAUGE_GAP > right - left && suffix.length()) {
    suffix = String();
    measure();
  }
  if (total + 2 * GAUGE_GAP > right - left) {
    markHalf = 5;
    measure();
  }
  const float gap = max(0.0f, (right - left - total) / 2.0f);
  float x = left;
  for (uint8_t i = 0; i < 3; i++) {
    const int16_t cell = lroundf(x);
    const int16_t gaugeX = cell - 10;
    if (i == 0 || gap >= GAUGE_GAP) {
      drawTileGauge(*panelGauges[i], gaugeX, top - 2, top + 50);
    }
    if (panelGauges[i]->warn)
      drawLevelMarker(panelGauges[i]->severe, cell + widths[i] - markHalf - 1,
                      top - 3 + markHalf, markHalf);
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

bool outsideFeelsInVerdict(const Dashboard &data) {
  using OutdoorActivity::Status;
  const WeatherReport &weather = data.weather;
  if (!weather.available || weather.stale ||
      !Insights::notableChange(weather.temperatureC, weather.feelsLikeC)) return false;
  return (data.outdoor.status == Status::Layer && weather.feelsLikeC < OutdoorActivity::LAYER_C) ||
         (data.outdoor.status == Status::Heat && weather.feelsLikeC >= OutdoorActivity::HEAT_C);
}

// The number behind the verdict: rain chance, peak wind, feels-like or visibility.
// Empty for Go and when the reading is missing.
static String verdictValue(const Dashboard &data, bool &degrees) {
  using OutdoorActivity::Status;
  const auto &outlook = data.outdoor;
  const WeatherReport &weather = data.weather;
  degrees = false;
  switch (outlook.status) {
    case Status::Rain: case Status::Storm:
      return String(static_cast<int>(lroundf(outlook.rainChance))) + "%";
    case Status::Wind: return String(static_cast<int>(lroundf(outlook.peakWind))) + " km/h";
    case Status::Heat: case Status::Layer:
      if (!weather.available || !isfinite(weather.feelsLikeC)) break;
      degrees = true;
      return "Feels " + String(static_cast<int>(lroundf(weather.feelsLikeC)));
    case Status::Unavailable:
      if (outlook.snowOrFog && weather.available && weather.visibilityM < 5000)
        return String(weather.visibilityM / 1000, 1) + " km";
      break;
    case Status::Go: break;
  }
  return String();
}

// Black rounded chip with the verdict's number in white (dark on the inverted
// panel), at x..maxRight. Returns the x after it, or x when it does not fit.
static int16_t drawVerdictChip(const Dashboard &data, int16_t x, int16_t top, int16_t height,
                               const GFXfont *font, int16_t maxRight) {
  bool degrees;
  const String text = verdictValue(data, degrees);
  if (!text.length()) return x;
  constexpr int16_t pad = 10, ring = 4;
  const int16_t width = 2 * pad + textWidth(text, font) + (degrees ? degreeGap(ring) + 2 * ring : 0);
  if (x + width > maxRight) return x;
  canvas.fillRoundRect(x, top, width, height, 8, 0);
  const int16_t cap = capHeight(font, 1), baseline = top + (height + cap) / 2;
  const int16_t after = drawText(text, x + pad, baseline, font, Align::Left, 1, 1);
  if (degrees)
    for (int16_t r = ring; r >= ring - 1; r--)
      canvas.drawCircle(after + degreeGap(ring) + ring - 2, baseline - cap + ring, r, 1);
  return x + width;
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
  uint8_t titleSize = expanded ? 2 : 1;
  while (titleSize > 1 && textWidth(title, titleFont, titleSize) > right - titleX) titleSize--;
  if (textWidth(title, titleFont, titleSize) > right - titleX)
    titleFont = expanded ? &FreeSansBold18pt7b : &FreeSansBold12pt7b;
  const int16_t titleEnd =
      drawText(title, titleX, top + (expanded ? 74 + capHeight(titleFont, titleSize) / 2 : 72),
               titleFont, Align::Left, titleSize);
  // The verdict's number in a chip: under the title on the Outside screen,
  // else after the title if it fits.
  if (expanded) {
    // Rain, wind and nighttime visibility already have their own tiles.
    const bool daytimeVisibility = data.outdoor.snowOrFog && data.weather.isDay &&
        !data.weather.stale && data.weather.visibilityM < Insights::LOW_VISIBILITY_M;
    if (outsideFeelsInVerdict(data) || daytimeVisibility)
      drawVerdictChip(data, titleX, top + 110, 32, &FreeSansBold18pt7b, right);
  } else {
    drawVerdictChip(data, titleEnd + 10, top + 49, 27, &FreeSansBold12pt7b, right);
  }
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
  // "Warm" is most summer days here, so it stays off the alert bar.
  if (outlook.temperatureTag != OutdoorActivity::TemperatureTag::Warm &&
      !OutdoorActivity::tagRepeatsStatus(outlook.status, outlook.temperatureTag))
    c.temperatureTag = temperatureTagText(outlook.temperatureTag);
  c.temperatureSevere = outlook.temperatureTag == OutdoorActivity::TemperatureTag::Freezing ||
                        outlook.temperatureTag == OutdoorActivity::TemperatureTag::ExtremeHeat;
  c.storm = outlook.status == Status::Storm;
  c.wetNow = outlook.wetNow;
  c.dusty = outlook.dusty;
  c.dustKnown = outlook.dustKnown;
  if (hourly.available && hourly.dayCount() > 0) c.dust = hourly.hours[0].dust;
  c.wetBulb = weather.wetBulbC;
  c.feelsLike = weather.available ? weather.feelsLikeC : NAN;
  c.visibilityM = weather.visibilityM;
  c.gust = weather.gustKmh;
  c.uvNow = weather.uvIndex;
  c.dewPoint = weather.dewPointC;
  c.humidity = weather.available ? weather.humidity : NAN;
  c.aqi = data.air.aqi;
  for (uint8_t i = 0; i < Insights::POLLEN_TYPES; i++) c.pollen[i] = data.air.pollen[i];
  if (hourly.available && !hourly.stale && hourly.dayCount() > 1) {
    float cape[FORECAST_HOURS], millimetres[FORECAST_HOURS];
    for (uint8_t i = 0; i < hourly.dayCount(); i++) {
      cape[i] = hourly.hours[i].cape;
      millimetres[i] = hourly.hours[i].precipitation;
    }
    c.capeMax = Insights::maximum(cape, min<uint8_t>(hourly.dayCount(), 7));  // Now to +6 h.
    c.rain24h = Insights::total(millimetres, hourly.dayCount());
    c.rainNextHour = hourly.hours[1].precipitation;
    c.uvNext = hourly.hours[1].uv;
  }
  const NextHourBuckets buckets = nextHourBuckets(data);
  if (buckets.later && buckets.later->hasTemperature && isfinite(weather.temperatureC))
    c.temperatureChange = buckets.later->temperature - weather.temperatureC;
  c.pressureChange = Pressure::change(data.pressure);
  return c;
}

void drawAlertPictogram(Insights::AlertIcon kind, int16_t cx, int16_t cy, bool severe,
                        int16_t scale) {
  constexpr uint8_t masks[][8] = {
      {},                                                    // Generic (drawn separately)
      {0x0C, 0x18, 0x30, 0x7E, 0x0C, 0x18, 0x30, 0x20},    // Storm: lightning
      {0x10, 0x38, 0x38, 0x7C, 0x7C, 0x38, 0x13, 0x02},    // Rain: drops
      {0x06, 0x01, 0xFE, 0x00, 0x7F, 0x00, 0xFC, 0x06},    // Wind: curled streaks
      {0x18, 0x3C, 0x7E, 0x00, 0xFF, 0x00, 0x7E, 0x00},    // Fog: cloud over bands
      {0xC0, 0xC6, 0x06, 0x30, 0x31, 0x80, 0x8C, 0x0C},    // Dust: coarse particles
      {0x00, 0x18, 0x3C, 0xFF, 0xA5, 0x7E, 0x3C, 0x00},    // Poor air: mask
      {0x10, 0x28, 0x28, 0x44, 0x54, 0x64, 0x38, 0x00},    // Dry air: cracked drop
      {0x38, 0x28, 0x28, 0x38, 0x38, 0x7C, 0x7C, 0x38},    // Heat: thermometer
      {0x10, 0x92, 0x38, 0xFE, 0x38, 0x92, 0x10, 0x00},    // UV: sun
      {0x38, 0x6C, 0xD6, 0x6C, 0x38, 0x10, 0x18, 0x10},    // Pollen: flower
  };
  static_assert(sizeof(masks) / sizeof(*masks) == static_cast<uint8_t>(Insights::AlertIcon::Pollen) + 1);
  const int16_t size = 8 * scale;
  const int16_t x = cx - size / 2, y = cy - size / 2;
  if (!severe) canvas.fillRect(x - 1, y - 1, size + 2, size + 2, 1);
  const auto &rows = masks[static_cast<uint8_t>(kind)];
  for (uint8_t row = 0; row < 8; row++)
    for (uint8_t col = 0; col < 8; col++)
      if (rows[row] & (0x80 >> col))
        canvas.fillRect(x + col * scale, y + row * scale, scale, scale, severe ? 1 : 0);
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
  Insights::Conditions conditions = insightConditions(data);
  if (tall) {
    conditions.gust = nextHourGust(data);
    conditions.peakWind = data.outdoor.peakWind;
  }
  Insights::alerts(conditions, alerts);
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
  auto pill = [&](const String &label, int16_t width, bool severe,
                  const Insights::AlertIcon *kind) {
    if (draw) {
      const int16_t radius = tall ? 8 : 6;
      if (severe) {
        canvas.fillRoundRect(x, top, width, height, radius, 0);
      } else {
        fillDots(x + 3, top + 3, x + width - 3, top + height - 3);
        canvas.drawRoundRect(x, top, width, height, radius, 0);
        canvas.drawRoundRect(x + 1, top + 1, width - 2, height - 2, radius - 1, 0);
      }
      int16_t textX = x + width / 2;
      if (kind) {
        const int16_t half = tall ? 12 : 10, cx = x + (tall ? 14 : 10) + half;
        const int16_t mid = top + height / 2 + (severe ? 0 : 1);
        if (tall && *kind != Insights::AlertIcon::Generic)
          drawAlertPictogram(*kind, cx, mid, severe);
        else if (severe) drawSevereMarker(cx, mid, half, 1);
        else drawWarningMarker(cx, mid, half);
        textX += icon / 2;
      }
      drawText(label, textX, top + (tall ? 28 : 21), &FreeSansBold12pt7b, Align::Center, 1,
               severe ? 1 : 0);
    }
    x += width + ALERT_GAP;
  };
  for (uint8_t i = 0; i < placed; i++) pill(alerts.text[i], widths[i], alerts.severe[i], &alerts.icons[i]);
  if (placed < alerts.count) {
    const String more = "+" + String(alerts.count - placed);
    // Severe alerts come first, so a hidden one makes every later one hidden too.
    pill(more, pillWidth(more, false), alerts.severe[placed], nullptr);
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
  if (!DeviceProfile::CALENDAR || day.date.length() < 10) return 0;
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

// A warned band tile's sign sits inside it at the top right, beside its value;
// tiles reserve BAND_MARK px of the value line for it.
static constexpr int16_t BAND_MARK_HALF = 8, BAND_MARK = 2 * BAND_MARK_HALF + 6;

static void drawBandMarker(const TileGauge &g, int16_t right, int16_t capTop) {
  if (g.warn)
    drawLevelMarker(g.severe, right - BAND_MARK_HALF - 1, capTop + BAND_MARK_HALF, BAND_MARK_HALF);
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
  for (uint8_t i = 0; i < hourly.dayCount(); i++) {
    const auto &hour = hourly.hours[i];
    const bool inDay = today.length() && hour.time.startsWith(today) &&
                       strcmp(hour.time.c_str(), data.weather.observedAt.c_str()) >= 0;
    uv[i] = !todayOnly || inDay ? hour.uv : NAN;
    aqi[i] = hour.aqi;
  }
  readings.uvPeakHour = Insights::peakIndex(uv, hourly.dayCount());
  if (readings.uvPeakHour >= 0) readings.uvPeak = uv[readings.uvPeakHour];
  readings.airTrendHour = Insights::aqiTrendIndex(readings.airNow, aqi, hourly.dayCount());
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
  // At night UV is 0, so its tile shows visibility instead: the gauge fills
  // as it drops to 0 km, warning under 2 km and severe (fog) under 1 km.
  const float seeKm = data.weather.available && !data.weather.stale ?
      data.weather.visibilityM / 1000 : NAN;
  const bool visibilityTile = !data.weather.isDay && isfinite(seeKm);
  if (visibilityTile) {
    const float lowKm = Insights::LOW_VISIBILITY_M / 1000;
    TileGauge &g = gauges[UvGauge];
    g = linearGauge(10 - fminf(seeKm, 10), 10, {10 - lowKm, 9}, seeKm < lowKm);
    g.severe = seeKm < 1;
    g.warn |= g.severe;
  }
  const String labels[] = {"Rain", "Wind km/h", "Humidity",
                           visibilityTile ? "Visibility" : "UV now", "US AQI"};
  String values[] = {
      metrics.values[0], metrics.values[1], metrics.values[2],
      visibilityTile ? String(seeKm, seeKm < 10 ? 1 : 0) + " km" :
          isfinite(uv) ? String(lroundf(uv)) : String("--"),
      isfinite(readings.airNow) ? String(lroundf(readings.airNow)) : String("--")};
  const auto fitText = [&](const String &text, int16_t x, int16_t baseline,
                           const GFXfont *preferred, const GFXfont *small) {
    const GFXfont *font = textWidth(text, preferred) <= textWidthLimit ? preferred : small;
    if (textWidth(text, font) <= textWidthLimit) drawText(text, x, baseline, font);
  };
  for (uint8_t i = 0; i < 5; i++) {
    const int16_t x = left + i * cell;
    if (gauges[i].warn && !gauges[i].severe) fillDots(x - 5, rule + 4, x + cell - 14, bottom);
    // The gauge replaces the divider at the tile's left edge.
    drawTileGauge(gauges[i], x - 9, top - 4, bottom);
    // The level's sign at the tile's top right, beside the short label.
    if (gauges[i].warn) drawLevelMarker(gauges[i].severe, x + cell - 27, top + 4, 10);
    fitText(labels[i], x, top + 14, &FreeSansBold12pt7b, &FreeSansBold9pt7b);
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
    } else if ((i == 3 && !visibilityTile) || i == 4) {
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
  if (visibilityTile)
    detail(seeKm < 1 ? "Fog" : seeKm * 1000 < Insights::LOW_VISIBILITY_M ? "Poor" :
           seeKm < 5 ? "Hazy" : seeKm < 10 ? "Good" : "Clear", 3, line1);
  else
    detail(Insights::uvCategory(uv), 3, line1);
  detail(Insights::aqiCategory(readings.airNow), 4, line1);
  if (!visibilityTile && readings.uvPeakHour >= 0) {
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
  if (isfinite(readings.airNow)) {
    const auto &air = data.air.aqiDetail;
    if (const char *pollutant = Insights::aqiPollutantName(air.pollutant)) {
      char text[32];
      if (isfinite(air.particles))
        snprintf(text, sizeof(text), "%s %.0f ug/m3", pollutant, air.particles);
      else
        snprintf(text, sizeof(text), "Driver: %s", pollutant);
      detail(text, 4, line3);
    }
  }
  // A severe warning turns its tile white on black, beside the gauge.
  for (uint8_t i = 0; i < 5; i++)
    if (gauges[i].severe)
      invertRoundRect(left + i * cell - 4, rule + 5, cell - 10, bottom - rule - 5, 8);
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
    widths[i] = max(max<int16_t>(38 + textWidth(tiles[i].value, &FreeSansBold18pt7b) +
                                     (tiles[i].gauge.warn ? BAND_MARK : 0),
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
    drawTileGauge(tiles[i].gauge, ix - 8, top + 6, top + 84);
    drawBandMarker(tiles[i].gauge, ix + widths[i], top + 6);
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
      if (tiles[i].gauge.warn) value += BAND_MARK;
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
      drawTileGauge(tile.gauge, ix - 8, top + 4, top + 46);
      drawBandMarker(tile.gauge, ix + widths[i], top + 3);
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

// One line of regular words and bold values; a finite `celsius`
// draws that temperature with a degree ring instead of `text`.
struct FillRun {
  String text;
  bool bold = false;
  float celsius = NAN;
};

struct FillStyle {
  const GFXfont *regular, *bold;
  int16_t baseline, ring;
};

static int16_t lineWidth(const FillRun *runs, uint8_t count, const FillStyle &style) {
  int16_t width = 0;
  for (uint8_t i = 0; i < count; i++) {
    const FillRun &run = runs[i];
    const GFXfont *font = run.bold ? style.bold : style.regular;
    // Include trailing spaces and glyph advance between separately drawn runs.
    width += isfinite(run.celsius) ?
        textWidth(String(static_cast<long>(lroundf(run.celsius))), font) +
            degreeGap(style.ring) + 2 * style.ring + 1 :
        max<int16_t>(textWidth(run.text, font),
                     textWidth(run.text + "M", font) - textWidth("M", font));
  }
  return width;
}

static void drawLine(const FillRun *runs, uint8_t count, int16_t x, const FillStyle &style) {
  for (uint8_t i = 0; i < count; i++) {
    const GFXfont *font = runs[i].bold ? style.bold : style.regular;
    x = isfinite(runs[i].celsius) ?
        drawTemperature(runs[i].celsius, x, style.baseline, font, Align::Left, 1, style.ring) :
        drawText(runs[i].text, x, style.baseline, font);
  }
}

static String clockText(int64_t minute) {
  char text[6];
  snprintf(text, sizeof(text), "%02d:%02d", static_cast<int>(minute / 60 % 24),
           static_cast<int>(minute % 60));
  return String(text);
}

// Fills the alert row after its cards (left..right, a 40 px row from `top`) with
// the first that has something to say and fits: (A) when rain starts or stops
// within 12 hours; (B) the rain chance of the coming
// hours; (C) tomorrow's high and low after sunset;
// (D) the next sunrise and sunset with the day length. Each tries a short form.
void drawAlertFill(const Dashboard &data, int64_t now, int16_t left, int16_t right, int16_t top) {
  const WeatherReport &weather = data.weather;
  const HourlyReport &hourly = data.hourly;
  const int16_t width = right - left;
  if (width < 100 || !weather.available || weather.stale || now < 0) return;
  const FillStyle styles[] = {{&FreeSans18pt7b, &FreeSansBold18pt7b, int16_t(top + 31), 4},
                              {&FreeSans12pt7b, &FreeSansBold12pt7b, int16_t(top + 27), 3}};
  const auto fits = [&](const FillRun *runs, uint8_t count) {
    for (const FillStyle &style : styles) {
      if (lineWidth(runs, count, style) > width) continue;
      drawLine(runs, count, left, style);
      return true;
    }
    return false;
  };

  const auto ending = [&](int i) { return DataParse::minuteOf(hourly.hours[i].time.c_str()); };
  const int64_t firstEnd = now - now % 60 + 60;
  int first = 0, last = 0;
  if (hourly.available && !hourly.stale) {
    while (first < hourly.dayCount() && ending(first) < firstEnd) first++;
    last = first;
    while (last < hourly.dayCount() && last - first < 12 &&
           ending(last) == firstEnd + (last - first) * 60) last++;
  }
  const auto chanceAt = [&](uint8_t i) {
    const HourForecast &h = hourly.hours[first + i];
    return h.hasRain ? h.rain : NAN;
  };
  const auto amountAt = [&](uint8_t i) { return hourly.hours[first + i].precipitation; };

  // (A) The next wet/dry change; the rain tile already shows the next-hour chance.
  const HourlyView::RainChange change =
      HourlyView::nextRainChange(last - first, data.outdoor.wetNow, chanceAt, amountAt);
  if (change.index > 0) {
    const FillRun runs[] = {{change.toDry ? "Dry from " : "Rain from "},
                            {clockText(ending(first + change.index) - 60), true}};
    if (fits(runs, 2)) return;
  }

  // (B) Rain chance per forecast hour, starting with the hour containing now.
  {
    constexpr int16_t columnPadding = 24;
    int16_t column = textWidth("100%", &FreeSansBold12pt7b) + columnPadding;
    const int columns = min(6, min(last - first, width / column));
    const int16_t largeColumn = textWidth("100%", &FreeSansBold18pt7b) + columnPadding;
    const bool large = columns * largeColumn <= width;
    if (large) column = largeColumn;
    const GFXfont *valueFont = large ? &FreeSansBold18pt7b : &FreeSansBold12pt7b;
    bool rainy = false;
    for (int i = first; i < first + columns; i++)
      rainy |= hourly.hours[i].hasRain && hourly.hours[i].rain >= 20;
    if (rainy && columns >= 3) {
      for (int c = 0; c < columns; c++) {
        const HourForecast &h = hourly.hours[first + c];
        const int16_t barX = left + c * column, x = barX + 13;
        drawText(clockText(ending(first + c) - 60).substring(0, 2), x, top + 14, &FreeSans12pt7b);
        drawText(h.hasRain ? String(static_cast<int>(lroundf(h.rain))) + "%" : String("--"), x,
                 top + 42, valueFont);
        const int16_t barTop = top + 2, barHeight = 36;
        if (h.hasRain) {
          canvas.drawRect(barX, barTop, 7, barHeight, 0);
          const int16_t fill = lroundf((barHeight - 2) * fminf(fmaxf(h.rain / 100, 0), 1));
          canvas.fillRect(barX + 1, barTop + barHeight - 1 - fill, 5, fill, 0);
        }
      }
      return;
    }
  }

  // (C) Today's range is already in the hero.
  const auto *sunToday = Timeline::sunDayAt(weather.sun, FORECAST_DAYS, now);
  if (sunToday && now >= sunToday->set) {
    const int64_t tomorrow = now - now % 1440 + 1440;
    for (const ForecastDay &f : weather.forecast) {
      if (DataParse::minuteOf((f.date + "T00:00").c_str()) != tomorrow ||
          !isfinite(f.highC) || !isfinite(f.lowC)) continue;
      const FillRun runs[] = {{"Tomorrow ", true},
                              {"", true, f.highC}, {" / "}, {"", false, f.lowC}};
      if (fits(runs, 4)) return;
      break;
    }
  }

  // (D) Next sunrise and sunset, and the day length.
  {
    int64_t rise = -1, set = -1, length = -1;
    for (uint8_t i = 0; i < FORECAST_DAYS; i++) {
      const Timeline::SunDay &sun = weather.sun[i];
      if (!sun.available()) continue;
      if (sun.rise > now && (rise < 0 || sun.rise < rise)) rise = sun.rise;
      if (sun.set > now && (set < 0 || sun.set < set)) {
        set = sun.set;
        length = sun.set - sun.rise;
      }
    }
    if (rise < 0 && set < 0) return;
    FillRun runs[6];
    const bool riseFirst = rise >= 0 && (set < 0 || rise < set);
    runs[0].text = riseFirst ? "Sunrise " : "Sunset ";
    runs[1].text = clockText(riseFirst ? rise : set);
    runs[1].bold = true;
    if (rise < 0 || set < 0) {
      fits(runs, 2);
      return;
    }
    runs[2].text = riseFirst ? "   Sunset " : "   Sunrise ";
    runs[3].text = clockText(riseFirst ? set : rise);
    runs[3].bold = true;
    runs[4].text = "   Day ";
    runs[5].text = String(static_cast<int>(length / 60)) + " h " +
                   (length % 60 < 10 ? "0" : "") + String(static_cast<int>(length % 60));
    runs[5].bold = true;
    if ((rise / 1440 == set / 1440 && fits(runs, 6)) || fits(runs, 4)) return;
    fits(runs, 2);
  }
}
