// Converts the weather part of the dashboard to and from its bounded RTC
// snapshot (retained_dashboard.h), so a deep-sleep wake can redraw without fetching.
#include "retained_weather.h"

#include <string.h>
#include "data_parse.h"

void saveRetainedDashboard(const Dashboard &data, Retained::Snapshot &retainedSnapshot,
                           RetainedValue::Snapshot<WeatherFetchTime> &weatherFetchSnapshot) {
  memset(&retainedSnapshot, 0, sizeof(retainedSnapshot));
  Retained::Data &saved = retainedSnapshot.data;
  const WeatherReport &weather = data.weather;
  Retained::Weather &w = saved.weather;
  w.temperature = weather.temperatureC;
  w.feelsLike = weather.feelsLikeC;
  w.high = weather.highC;
  w.low = weather.lowC;
  w.wind = weather.windSpeedKmh;
  w.direction = weather.windDirection;
  w.precipitation = weather.precipitationMm;
  w.aqi = data.air.aqi;
  w.aqiDetail = data.air.aqiDetail;
  w.gust = weather.gustKmh;
  w.dewPoint = weather.dewPointC;
  w.wetBulb = weather.wetBulbC;
  w.visibility = weather.visibilityM;
  w.uv = weather.uvIndex;
  w.pressure = weather.pressureHpa;
  memcpy(w.pollen, data.air.pollen, sizeof(w.pollen));
  w.humidity = weather.humidity;
  w.code = weather.weatherCode;
  w.isDay = weather.isDay;
  w.available = weather.available;
  w.stale = weather.stale;
  weather.observedAt.toCharArray(w.observedAt, sizeof(w.observedAt));
  for (uint8_t i = 0; i < FORECAST_DAYS; i++) {
    const ForecastDay &day = weather.forecast[i];
    Retained::Day &kept = w.days[i];
    kept.date = Retained::encodeDayDate(day.date.c_str());
    const Timeline::SunDay &sun = weather.sun[i];
    Retained::packDay({day.highC, day.lowC, day.sunshineS, day.daylightS, day.weatherCode,
                       day.rainChance, sun.rise, sun.set, sun.civil, sun.twilight},
                      kept);
  }
  saved.hourly.count = data.hourly.count;
  saved.hourly.available = data.hourly.available;
  saved.hourly.stale = data.hourly.stale;
  for (uint8_t i = 0; i < FORECAST_HOURS; i++) {
    const HourForecast &source = data.hourly.hours[i];
    Retained::Hour &hour = saved.hourly.hours[i];
    hour.time = Retained::encodeHourTime(source.time.c_str());
    Retained::packHour({source.temperature, source.wind, source.rain, source.code, source.gust,
                        source.dust, source.precipitation, source.uv, source.cloud, source.cape,
                        source.aqi, source.feels, source.humidity},
                       hour);
    hour.flags = (source.hasTemperature ? 1 : 0) |
                 (source.hasWind ? 2 : 0) |
                 (source.hasRain ? 4 : 0) |
                 (source.hasCode ? 8 : 0);
  }
  saved.pressure = Retained::packPressure(data.pressure);
  saved.events = Retained::packEvents(data.events);
  saved.outdoor = data.outdoor;
  retainedSnapshot.checksum = Retained::checksum(saved);
  retainedSnapshot.magic = Retained::MAGIC;
  WeatherFetchTime fetched = {};
  weather.fetchedAt.toCharArray(fetched.local, sizeof(fetched.local));
  RetainedValue::save(weatherFetchSnapshot, fetched);
}

static bool retainedStringsValid(const Retained::Data &data) {
  if (!memchr(data.weather.observedAt, '\0', sizeof(data.weather.observedAt)) ||
      data.hourly.count > FORECAST_HOURS) return false;
  for (const Retained::Day &day : data.weather.days) {
    char date[11];
    if (!Retained::decodeDayDate(day.date, date) || day.rain > 100) return false;
  }
  for (size_t i = 0; i < Retained::HOURS; i++) {
    char time[17];
    if (!Retained::decodeHourTime(data.hourly.hours[i].time, time) ||
        (i < data.hourly.count && !time[0])) return false;
  }
  return true;
}

bool restoreRetainedDashboard(Dashboard &data, Retained::Snapshot &retainedSnapshot,
                              RetainedValue::Snapshot<WeatherFetchTime> &weatherFetchSnapshot) {
  if (!Retained::valid(retainedSnapshot) ||
      !retainedStringsValid(retainedSnapshot.data)) return false;
  const Retained::Data &saved = retainedSnapshot.data;
  if (!Retained::unpackEvents(saved.events, data.events)) {
    data.events = {};
    return false;
  }
  const Retained::Weather &w = saved.weather;
  WeatherReport &weather = data.weather;
  weather.temperatureC = w.temperature;
  weather.feelsLikeC = w.feelsLike;
  weather.highC = w.high;
  weather.lowC = w.low;
  weather.windSpeedKmh = w.wind;
  weather.windDirection = w.direction;
  weather.precipitationMm = w.precipitation;
  data.air.aqi = w.aqi;
  data.air.aqiDetail = w.aqiDetail.pollutant <= Insights::AqiPollutant::None ?
      w.aqiDetail : Insights::AqiDetail{};
  weather.gustKmh = w.gust;
  weather.dewPointC = w.dewPoint;
  weather.wetBulbC = w.wetBulb;
  weather.visibilityM = w.visibility;
  weather.uvIndex = w.uv;
  weather.pressureHpa = w.pressure;
  memcpy(data.air.pollen, w.pollen, sizeof(w.pollen));
  weather.humidity = w.humidity;
  weather.weatherCode = w.code;
  weather.isDay = w.isDay;
  weather.available = w.available;
  weather.stale = w.stale;
  weather.observedAt = w.observedAt;
  WeatherFetchTime fetched = {};
  if (RetainedValue::restore(weatherFetchSnapshot, fetched) &&
      memchr(fetched.local, '\0', sizeof(fetched.local)) &&
      DataParse::minuteOf(fetched.local) >= 0)
    weather.fetchedAt = fetched.local;
  for (uint8_t i = 0; i < FORECAST_DAYS; i++) {
    ForecastDay &day = weather.forecast[i];
    const Retained::Day &kept = w.days[i];
    char date[11] = {};
    Retained::decodeDayDate(kept.date, date);
    day.date = date;
    const Retained::DayValues v = Retained::unpackDay(kept);
    day.highC = v.high;
    day.lowC = v.low;
    day.weatherCode = v.code;
    day.rainChance = v.rain;
    day.sunshineS = v.sunshine;
    day.daylightS = v.daylight;
    weather.sun[i] = {v.rise, v.set, v.civil, v.twilight};
  }
  data.hourly.count = saved.hourly.count;
  data.hourly.available = saved.hourly.available;
  data.hourly.stale = saved.hourly.stale;
  for (uint8_t i = 0; i < FORECAST_HOURS; i++) {
    const Retained::Hour &source = saved.hourly.hours[i];
    HourForecast &hour = data.hourly.hours[i];
    char time[17] = {};
    Retained::decodeHourTime(source.time, time);
    hour.time = time;
    const Retained::HourValues v = Retained::unpackHour(source);
    hour.temperature = v.temperature;
    hour.wind = v.wind;
    hour.rain = v.rain;
    hour.code = v.code;
    hour.gust = v.gust;
    hour.dust = v.dust;
    hour.precipitation = v.precipitation;
    hour.uv = v.uv;
    hour.cloud = v.cloud;
    hour.cape = v.cape;
    hour.aqi = v.aqi;
    hour.feels = v.feels;
    hour.humidity = v.humidity;
    hour.hasTemperature = source.flags & 1;
    hour.hasWind = source.flags & 2;
    hour.hasRain = source.flags & 4;
    hour.hasCode = source.flags & 8;
  }
  data.pressure = Retained::unpackPressure(saved.pressure);
  if (Retained::outlookValid(saved.outdoor)) data.outdoor = saved.outdoor;
  return true;
}
