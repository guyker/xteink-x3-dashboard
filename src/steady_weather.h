#pragma once

#include "data_parse.h"
#include "insights.h"
#include "outdoor_activity.h"

namespace SteadyWeather {
struct Hour {
  int64_t minute;
  float code, temperature, wind, gust, rain, precipitation, uv, cloud, cape, dust, aqi;
};

struct Current {
  int64_t minute;
  int code;
  bool isDay;
  float temperature, feelsLike, wind, direction, gust, rain, uv, humidity;
  float dewPoint, wetBulb, visibility, pressure, aqi;
};

inline bool near(float a, float b, float limit) { return fabsf(a - b) <= limit; }

inline bool calm(int code, float wind, float gust, float rain, float uv, float aqi) {
  return code >= 0 && code <= 3 && wind >= 0 && wind < 30 &&
      gust >= 0 && gust < Insights::STRONG_GUST_KMH && rain == 0 &&
      uv >= 0 && uv < Insights::UV_VERY_HIGH && aqi >= 0 && aqi <= Insights::AQI_POOR;
}

inline bool stableNow(const Current &old, const Current &now) {
  const auto tag = OutdoorActivity::temperatureTag(now.feelsLike);
  return old.minute >= 0 && now.minute > old.minute && now.minute - old.minute <= 60 &&
      now.code == old.code && now.isDay == old.isDay &&
      calm(old.code, old.wind, old.gust, old.rain, old.uv, old.aqi) &&
      calm(now.code, now.wind, now.gust, now.rain, now.uv, now.aqi) &&
      tag != OutdoorActivity::TemperatureTag::Freezing &&
      tag != OutdoorActivity::TemperatureTag::Hot &&
      tag != OutdoorActivity::TemperatureTag::ExtremeHeat &&
      tag == OutdoorActivity::temperatureTag(old.feelsLike) &&
      near(now.temperature, old.temperature, 2) && near(now.feelsLike, old.feelsLike, 2) &&
      near(now.wind, old.wind, 8) && near(now.gust, old.gust, 10) &&
      fabsf(remainderf(now.direction - old.direction, 360)) <= 45 &&
      near(now.uv, old.uv, 2) && near(now.aqi, old.aqi, 15) &&
      now.humidity > Insights::DRY_HUMIDITY && near(now.humidity, old.humidity, 10) &&
      now.dewPoint < Insights::MUGGY_DEW_POINT_C && near(now.dewPoint, old.dewPoint, 2) &&
      now.wetBulb < 26 && near(now.wetBulb, old.wetBulb, 2) &&
      now.visibility >= Insights::LOW_VISIBILITY_M && near(now.visibility, old.visibility, 3000) &&
      near(now.pressure, old.pressure, 1.5f);
}

// Check the bracketing hourly readings, not just the sample nearest the skipped wake.
template <typename ReadHour>
bool stableThrough(const Current &now, int64_t until, uint8_t count, ReadHour read) {
  if (now.minute < 0 || until <= now.minute) return false;
  int64_t expected = now.minute - now.minute % 60;
  float cloud = NAN, rain = NAN;
  for (uint8_t i = 0; i < count; i++) {
    const Hour hour = read(i);
    if (hour.minute < expected && !isfinite(cloud)) continue;
    if (hour.minute != expected || hour.code != now.code ||
        !calm(now.code, hour.wind, hour.gust, hour.precipitation, hour.uv, hour.aqi) ||
        !(hour.rain >= 0 && hour.rain <= 15 && hour.dust >= 0 &&
          hour.dust < OutdoorActivity::DUST_TAG_UG_M3 && hour.cape >= 0 && hour.cape < 1000 &&
          hour.cloud >= 0 && hour.cloud <= 100) ||
        !near(now.temperature, hour.temperature, 2) || !near(now.wind, hour.wind, 8) ||
        !near(now.gust, hour.gust, 10) || !near(now.uv, hour.uv, 2) ||
        !near(now.aqi, hour.aqi, 15) ||
        strcmp(Insights::uvCategory(now.uv), Insights::uvCategory(hour.uv)) != 0 ||
        strcmp(Insights::aqiCategory(now.aqi), Insights::aqiCategory(hour.aqi)) != 0)
      return false;
    if (!isfinite(cloud)) {
      cloud = hour.cloud;
      rain = hour.rain;
    } else if (!near(cloud, hour.cloud, 15) || !near(rain, hour.rain, 10)) {
      return false;
    }
    if (expected >= until) return true;
    expected += 60;
  }
  return false;
}
}  // namespace SteadyWeather
