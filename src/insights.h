#pragma once
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Derived dashboard values: weather warnings, air-quality labels and trends,
// the 24-hour rain summary and daylight text. Pure functions for host tests.
namespace Insights {
constexpr uint8_t MAX_ALERTS = 16;
constexpr size_t ALERT_TEXT = 28;
constexpr uint8_t POLLEN_TYPES = 6;
constexpr uint8_t AQI_TREND_HOURS = 18;
constexpr float AQI_TREND_CHANGE = 20;
constexpr float RAIN_LIKELY = 40;
constexpr float STRONG_GUST_KMH = 50;
constexpr float AQI_POOR = 100, AQI_UNHEALTHY = 150;
constexpr float UV_HIGH = 6, UV_VERY_HIGH = 8;
// Rapid changes (dashboard heuristics): air temperature by the end of the next
// hour, and observed sea-level pressure over three hours.
// Tuned for the humid coastal plain (Kfar Saba), where summer dew points of
// 20-24 C and 10-20 mm rainy days are ordinary (dashboard heuristics).
constexpr float MUGGY_DEW_POINT_C = 23, DRY_HUMIDITY = 25, SHARAV_FEELS_C = 30;
constexpr float HEAVY_RAIN_MM = 20, VERY_HEAVY_RAIN_MM = 50, DOWNPOUR_MM = 8;
// Low visibility below this (haze is common on the coastal plain); fog below 1 km.
constexpr float LOW_VISIBILITY_M = 2000;
constexpr float RAPID_TEMPERATURE_C = 4, PRESSURE_FALL_HPA = 3;
constexpr float SEVERE_DUST_UG_M3 = 200;  // "Heavy dust" and above.

// Order matches the air-quality request and the check order for the pollen alert.
static const char *const POLLEN_KEYS[POLLEN_TYPES] = {
    "olive_pollen", "grass_pollen", "birch_pollen", "alder_pollen", "mugwort_pollen",
    "ragweed_pollen"};
static const char *const POLLEN_ALERTS[POLLEN_TYPES] = {
    "Olive pollen", "Grass pollen", "Birch pollen", "Alder pollen", "Mugwort pollen",
    "Ragweed pollen"};
// Grains/m3 at which the dashboard shows a pollen alert (dashboard heuristic).
static const float POLLEN_LIMITS[POLLEN_TYPES] = {200, 50, 100, 100, 50, 20};

struct Conditions {
  const char *temperatureTag = nullptr;  // From the outdoor outlook; null for none.
  bool temperatureSevere = false;        // The tag is Freezing or Extreme heat.
  bool outlookKnown = false;             // Forecast covers the next hour, including snow/fog.
  bool storm = false;                    // Outlook status is Storm.
  bool wetNow = false, dusty = false, dustKnown = false;
  float wetBulb = NAN, capeMax = NAN, rain24h = NAN, rainNextHour = NAN;
  float visibilityM = NAN, gust = NAN, aqi = NAN, uvNow = NAN, uvNext = NAN, dewPoint = NAN;
  float humidity = NAN, dust = NAN;  // Modeled dust in ug/m3 for the current hour.
  float peakWind = NAN;              // When provided, also warn for strong sustained wind.
  float feelsLike = NAN;
  float temperatureChange = NAN;     // Forecast change by the end of the next hour.
  float pressureChange = NAN;        // Observed change over the last three hours.
  float pollen[POLLEN_TYPES] = {NAN, NAN, NAN, NAN, NAN, NAN};
};

enum class AlertIcon : uint8_t { Generic, Storm, Rain, Wind, Fog, Dust, Air, Dry, Heat, Uv, Pollen };

// Alerts are warnings, or severe when the condition is dangerous or disruptive.
struct Alerts {
  char text[MAX_ALERTS][ALERT_TEXT];
  bool severe[MAX_ALERTS] = {};
  AlertIcon icons[MAX_ALERTS] = {};
  uint8_t count = 0;

  __attribute__((format(printf, 2, 3))) void add(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vadd(false, format, args);
    va_end(args);
  }
  __attribute__((format(printf, 2, 3))) void addSevere(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vadd(true, format, args);
    va_end(args);
  }
  __attribute__((format(printf, 4, 5))) void add(AlertIcon icon, bool isSevere,
                                                const char *format, ...) {
    va_list args;
    va_start(args, format);
    vadd(isSevere, format, args, icon);
    va_end(args);
  }
  void vadd(bool isSevere, const char *format, va_list args, AlertIcon icon = AlertIcon::Generic) {
    if (count >= MAX_ALERTS) return;
    severe[count] = isSevere;
    icons[count] = icon;
    vsnprintf(text[count++], ALERT_TEXT, format, args);
  }
};

// Dust level words for the alert bar, by modeled dust concentration (ug/m3);
// a dashboard heuristic. Unknown concentration keeps the plain "Dusty".
inline const char *dustLevel(float dust) {
  if (!isfinite(dust)) return "Dusty";
  if (dust < 100) return "Light dust";
  if (dust < 200) return "Moderate dust";
  if (dust < 500) return "Heavy dust";
  return "Severe dust";
}

inline const char *airAlert(float aqi) {
  if (aqi > AQI_UNHEALTHY) return "Unhealthy air";
  if (aqi > AQI_POOR) return "Poor air";
  return nullptr;
}

enum class AqiPollutant : uint8_t { Pm25, Pm10, Ozone, No2, So2, Co, None };
constexpr uint8_t AQI_POLLUTANTS = static_cast<uint8_t>(AqiPollutant::None);
constexpr const char *AQI_SUBINDEX_KEYS[AQI_POLLUTANTS] = {
    "us_aqi_pm2_5", "us_aqi_pm10", "us_aqi_ozone", "us_aqi_nitrogen_dioxide",
    "us_aqi_sulphur_dioxide", "us_aqi_carbon_monoxide"};

struct AqiDetail {
  float particles = NAN;  // Current PM concentration (ug/m3), not its AQI sub-index.
  AqiPollutant pollutant = AqiPollutant::None;
};

inline AqiPollutant aqiDriver(float aqi, const float (&subindices)[AQI_POLLUTANTS]) {
  if (!isfinite(aqi) || aqi <= 0) return AqiPollutant::None;
  AqiPollutant driver = AqiPollutant::None;
  for (uint8_t i = 0; i < AQI_POLLUTANTS; i++) {
    // The feed's overall AQI is the maximum of the sub-indices. A tie or
    // inconsistent inputs do not identify a single driver.
    if (subindices[i] > aqi) return AqiPollutant::None;
    if (subindices[i] != aqi) continue;
    if (driver != AqiPollutant::None) return AqiPollutant::None;
    driver = static_cast<AqiPollutant>(i);
  }
  return driver;
}

inline const char *aqiPollutantName(AqiPollutant pollutant) {
  constexpr const char *names[AQI_POLLUTANTS] = {"PM2.5", "PM10", "Ozone", "NO2", "SO2", "CO"};
  const uint8_t i = static_cast<uint8_t>(pollutant);
  return i < AQI_POLLUTANTS ? names[i] : nullptr;
}

// Most important first; the alert bar shows as many as fit, then "+N".
inline void alerts(const Conditions &c, Alerts &out) {
  out.count = 0;
  if (c.temperatureTag && c.temperatureSevere) out.addSevere("%s", c.temperatureTag);
  else if (c.temperatureTag) out.add("%s", c.temperatureTag);
  if (c.wetBulb >= 28) out.add(AlertIcon::Heat, true, "Heat danger");
  else if (c.wetBulb >= 26) out.add(AlertIcon::Heat, false, "Heat stress");
  if (c.temperatureChange <= -RAPID_TEMPERATURE_C) out.add("Cooling fast");
  else if (c.temperatureChange >= RAPID_TEMPERATURE_C) out.add("Warming fast");
  if (!c.storm && c.capeMax >= 1000) out.add(AlertIcon::Storm, false, "Storm risk");
  if (c.pressureChange <= -PRESSURE_FALL_HPA) out.add("Pressure falling fast");
  if (c.rain24h >= VERY_HEAVY_RAIN_MM)
    out.add(AlertIcon::Rain, true, "Very heavy rain %.0f mm", c.rain24h);
  else if (c.rain24h >= HEAVY_RAIN_MM)
    out.add(AlertIcon::Rain, false, "Heavy rain %.0f mm", c.rain24h);
  else if (c.rainNextHour >= DOWNPOUR_MM) out.add(AlertIcon::Rain, true, "Downpour");
  if (c.wetNow) out.add(AlertIcon::Rain, false, "Wet");
  if (c.visibilityM < 1000) out.add(AlertIcon::Fog, true, "Fog %.0f m", c.visibilityM);
  else if (c.visibilityM < LOW_VISIBILITY_M)
    out.add(AlertIcon::Fog, false, "Visibility %.1f km", c.visibilityM / 1000);
  if (c.peakWind >= STRONG_GUST_KMH && (!isfinite(c.gust) || c.peakWind > c.gust))
    out.add(AlertIcon::Wind, true, "Wind %.0f km/h", c.peakWind);
  else if (c.gust >= STRONG_GUST_KMH)
    out.add(AlertIcon::Wind, true, "Gusts %.0f km/h", c.gust);
  if (c.dusty) out.add(AlertIcon::Dust, c.dust >= SEVERE_DUST_UG_M3, "%s", dustLevel(c.dust));
  if (const char *air = airAlert(c.aqi)) out.add(AlertIcon::Air, c.aqi > AQI_UNHEALTHY, "%s", air);
  for (uint8_t i = 0; i < POLLEN_TYPES; i++) {
    if (c.pollen[i] >= POLLEN_LIMITS[i]) {
      out.add(AlertIcon::Pollen, false, "%s", POLLEN_ALERTS[i]);
      break;
    }
  }
  const float uv = fmaxf(isfinite(c.uvNow) ? c.uvNow : 0, isfinite(c.uvNext) ? c.uvNext : 0);
  // UV 6-7 is routine here from spring to autumn; the tiles still show it.
  if (uv >= UV_VERY_HIGH) out.add(AlertIcon::Uv, true, "UV very high");
  if (c.dewPoint >= MUGGY_DEW_POINT_C) out.add("Muggy");
  // Hot and dry together is a sharav (hamsin); otherwise just dry air.
  if (c.humidity <= DRY_HUMIDITY)
    out.add(AlertIcon::Dry, false, c.feelsLike >= SHARAV_FEELS_C ? "Sharav" : "Dry air");
  if (c.outlookKnown && !c.dustKnown && !c.dusty) out.add("Air ?");
  // Severe alerts first, each level keeping the order above.
  uint8_t severeCount = 0;
  for (uint8_t i = 0; i < out.count; i++) {
    if (!out.severe[i]) continue;
    const AlertIcon movedIcon = out.icons[i];
    char moved[ALERT_TEXT];
    memcpy(moved, out.text[i], ALERT_TEXT);
    for (uint8_t j = i; j > severeCount; j--) {
      memcpy(out.text[j], out.text[j - 1], ALERT_TEXT);
      out.severe[j] = out.severe[j - 1];
      out.icons[j] = out.icons[j - 1];
    }
    memcpy(out.text[severeCount], moved, ALERT_TEXT);
    out.icons[severeCount] = movedIcon;
    out.severe[severeCount++] = true;
  }
}

// Change from the current hourly bucket to the next one on the Outside tiles.
enum class Trend : int8_t { Down = -1, Steady = 0, Up = 1 };
constexpr float CHANCE_TREND_POINTS = 10, WIND_TREND_KMH = 5;
constexpr float RAIN_MM = 0.1f, HEAVIER_RATIO = 1.5f, HEAVIER_MM = 0.2f;

inline Trend trend(float now, float later, float threshold) {
  if (!isfinite(now) || !isfinite(later)) return Trend::Steady;
  if (later - now >= threshold) return Trend::Up;
  if (now - later >= threshold) return Trend::Down;
  return Trend::Steady;
}

// Forecast rain amount in the next bucket against the current one; null when
// neither has measurable rain or an amount is missing.
inline const char *rainIntensity(float nowMm, float laterMm, Trend &out) {
  out = Trend::Steady;
  if (!isfinite(nowMm) || !isfinite(laterMm)) return nullptr;
  const bool wetNow = nowMm >= RAIN_MM, wetLater = laterMm >= RAIN_MM;
  if (!wetNow && !wetLater) return nullptr;
  if (!wetNow) { out = Trend::Up; return "Rain starting"; }
  if (!wetLater) { out = Trend::Down; return "Rain ending"; }
  if (laterMm >= nowMm * HEAVIER_RATIO && laterMm - nowMm >= HEAVIER_MM) {
    out = Trend::Up;
    return "Heavier rain";
  }
  if (nowMm >= laterMm * HEAVIER_RATIO && nowMm - laterMm >= HEAVIER_MM) {
    out = Trend::Down;
    return "Lighter rain";
  }
  return "Steady rain";
}

// The sunrise or sunset within the next hour after local minute `now`.
inline bool sunCountdown(int64_t now, int64_t rise, int64_t set, bool &sunset, int &minutes) {
  if (now < 0) return false;
  const int64_t events[] = {rise, set};
  for (const int64_t at : events) {
    if (at > now && at - now <= 60) {
      sunset = at == set;
      minutes = static_cast<int>(at - now);
      return true;
    }
  }
  return false;
}

// US AQI bands; "poor" stands for the official "unhealthy for sensitive groups".
inline const char *aqiCategory(float aqi) {
  if (!isfinite(aqi) || aqi < 0) return "";
  if (aqi <= 50) return "good";
  if (aqi <= AQI_POOR) return "moderate";
  if (aqi <= AQI_UNHEALTHY) return "poor";
  if (aqi <= 200) return "unhealthy";
  if (aqi <= 300) return "very unhealthy";
  return "hazardous";
}

// WHO UV index categories by the rounded index.
inline const char *uvCategory(float uv) {
  if (!isfinite(uv) || uv < 0) return "";
  const long index = lroundf(uv);
  if (index <= 2) return "low";
  if (index <= 5) return "moderate";
  if (index <= 7) return "high";
  if (index <= 10) return "very high";
  return "extreme";
}

// Index (1..18) of the largest move of at least 20 from `now`, or -1.
inline int aqiTrendIndex(float now, const float *hourly, uint8_t count) {
  if (!isfinite(now)) return -1;
  int best = -1;
  float bestChange = 0;
  for (uint8_t i = 1; i < count && i <= AQI_TREND_HOURS; i++) {
    if (!isfinite(hourly[i])) continue;
    const float change = fabsf(hourly[i] - now);
    if (change > bestChange) {
      best = i;
      bestChange = change;
    }
  }
  return bestChange >= AQI_TREND_CHANGE ? best : -1;
}

// Index of the largest finite value, or -1.
inline int peakIndex(const float *values, uint8_t count, uint8_t first = 0) {
  int best = -1;
  for (uint8_t i = first; i < count; i++)
    if (isfinite(values[i]) && (best < 0 || values[i] > values[best])) best = i;
  return best;
}

// Sum of finite values from `first`; NAN if none.
inline float total(const float *values, uint8_t count, uint8_t first = 1) {
  float sum = 0;
  bool any = false;
  for (uint8_t i = first; i < count; i++) {
    if (!isfinite(values[i])) continue;
    sum += values[i];
    any = true;
  }
  return any ? sum : NAN;
}

// Largest finite value among the first `count` entries; NAN if none.
inline float maximum(const float *values, uint8_t count) {
  const int i = peakIndex(values, count);
  return i < 0 ? NAN : values[i];
}

// `clocks` holds "HH:MM" per hour; index 0 is the current hour. When the
// hours are dry, `laterDay` names the first later day with likely rain and
// `laterChance` its probability; pass null for none.
inline void rainSummary(const float *rain, const char (*clocks)[6], uint8_t count,
                        char *out, size_t size, const char *laterDay = nullptr,
                        int laterChance = -1, int hours = 24) {
  const int peak = peakIndex(rain, count, 1);
  if (peak < 0 || rain[peak] < RAIN_LIKELY) {
    if (laterDay && laterChance >= RAIN_LIKELY)
      snprintf(out, size, "Dry for %d h, rain %s %d%%", hours, laterDay, laterChance);
    else
      snprintf(out, size, "Mostly dry for the next %d hours", hours);
    return;
  }
  int first = 0;
  while (!(rain[first] >= RAIN_LIKELY)) first++;
  const int percent = static_cast<int>(lroundf(rain[peak]));
  if (first <= 1)
    snprintf(out, size, "Rain now, peak %d%% at %s", percent, clocks[peak]);
  else if (first == peak)
    snprintf(out, size, "Rain likely around %s (%d%%)", clocks[peak], percent);
  else
    snprintf(out, size, "Rain from %s, peak %d%% at %s", clocks[first], percent, clocks[peak]);
}

// Change of at least 2 degrees worth showing next to the description.
inline bool notableChange(float now, float later) {
  return isfinite(now) && isfinite(later) && fabsf(later - now) >= 2;
}

// Daily sunshine refers to tomorrow once today's sunset has passed.
inline bool sunshineTomorrow(int64_t observed, int64_t sunset, bool isDay) {
  if (observed < 0 || sunset < 0) return !isDay;
  return observed > sunset;
}

// "Daylight 10 h 03 min, +11 s" (or the short "Day 10 h 03, +2 min").
inline bool daylightText(float lengthS, float nextLengthS, bool shortForm, char *out,
                         size_t size) {
  if (!isfinite(lengthS) || !isfinite(nextLengthS) || lengthS <= 0) return false;
  const long minutes = lroundf(lengthS / 60);
  const long change = lroundf(nextLengthS - lengthS);
  char delta[12];
  if (labs(change) < 60) snprintf(delta, sizeof(delta), "%+ld s", change);
  else snprintf(delta, sizeof(delta), "%+ld min", lroundf((nextLengthS - lengthS) / 60));
  if (shortForm)
    snprintf(out, size, "Day %ld h %02ld, %s", minutes / 60, minutes % 60, delta);
  else
    snprintf(out, size, "Daylight %ld h %02ld min, %s", minutes / 60, minutes % 60, delta);
  return true;
}

// Labels placed left to right with `gap` between them, stopping at the first that does
// not fit. Returns how many to draw; if fewer than `count`, the caller draws a "+N"
// label and earlier labels are dropped until it fits too.
template <typename PlusWidth>
uint8_t fitRow(const int16_t *widths, uint8_t count, int16_t available, int16_t gap,
               PlusWidth plusWidth) {
  uint8_t placed = 0;
  int16_t used = 0;
  while (placed < count && used + widths[placed] <= available) used += widths[placed++] + gap;
  if (placed == count) return placed;
  while (placed > 0 && used + plusWidth(count - placed) > available)
    used -= widths[--placed] + gap;
  return placed;
}
}
