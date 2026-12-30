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
  memcpy(w.pollen, data.air.pollen, sizeof(w.pollen));
  w.humidity = weather.humidity;
  w.code = weather.weatherCode;
  w.isDay = weather.isDay;
  w.available = weather.available;
  w.stale = weather.stale;
  weather.observedAt.toCharArray(w.observedAt, sizeof(w.observedAt));
  for (uint8_t i = 0; i < FORECAST_DAYS; i++) {
    const ForecastDay &day = weather.forecast[i];
    day.date.toCharArray(w.days[i].date, sizeof(w.days[i].date));
    w.days[i].high = day.highC;
    w.days[i].low = day.lowC;
    w.days[i].code = day.weatherCode;
    w.days[i].rain = static_cast<int8_t>(day.rainChance);
    w.days[i].sunshine = day.sunshineS;
    w.days[i].daylight = day.daylightS;
    const Timeline::SunDay &sun = weather.sun[i];
    w.days[i].sun = {sun.rise, sun.set, sun.civil, sun.twilight};
  }
  saved.hourly.count = data.hourly.count;
  saved.hourly.available = data.hourly.available;
  saved.hourly.stale = data.hourly.stale;
  for (uint8_t i = 0; i < FORECAST_HOURS; i++) {
    const HourForecast &source = data.hourly.hours[i];
    Retained::Hour &hour = saved.hourly.hours[i];
    hour.time = Retained::encodeHourTime(source.time.c_str());
    hour.temperature = source.temperature;
    hour.wind = source.wind;
    hour.rain = source.rain;
    hour.code = source.code;
    hour.gust = source.gust;
    hour.dust = source.dust;
    hour.precipitation = source.precipitation;
    hour.uv = source.uv;
    hour.cloud = source.cloud;
    hour.cape = source.cape;
    hour.aqi = source.aqi;
    hour.flags = (source.hasTemperature ? 1 : 0) |
                 (source.hasWind ? 2 : 0) |
                 (source.hasRain ? 4 : 0) |
                 (source.hasCode ? 8 : 0);
  }
  saved.pressure = data.pressure;
  saved.events = data.events;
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
  for (const Retained::Day &day : data.weather.days)
    if (!memchr(day.date, '\0', sizeof(day.date)) || day.rain > 100) return false;
  for (size_t i = 0; i < Retained::HOURS; i++) {
    char time[17];
    if (!Retained::decodeHourTime(data.hourly.hours[i].time, time) ||
        (i < data.hourly.count && !time[0])) return false;
  }
  const Calendar::Events &events = data.events;
  if (events.count > Calendar::MAX_EVENTS || events.dateCount > Calendar::DATE_DAYS ||
      !memchr(events.fetchedFor, '\0', sizeof(events.fetchedFor))) return false;
  for (const Calendar::HebrewDate &date : events.dates)
    if (!memchr(date.date, '\0', sizeof(date.date)) ||
        !memchr(date.text, '\0', sizeof(date.text))) return false;
  for (const Calendar::Event &event : events.items)
    if (!memchr(event.date, '\0', sizeof(event.date)) ||
        !memchr(event.title, '\0', sizeof(event.title)) ||
        !memchr(event.hebrew, '\0', sizeof(event.hebrew)) ||
        event.kind > Calendar::Kind::None || event.icon > Calendar::Icon::UsFlag)
      return false;
  return true;
}

bool restoreRetainedDashboard(Dashboard &data, Retained::Snapshot &retainedSnapshot,
                              RetainedValue::Snapshot<WeatherFetchTime> &weatherFetchSnapshot) {
  if (!Retained::valid(retainedSnapshot) ||
      !retainedStringsValid(retainedSnapshot.data)) return false;
  const Retained::Data &saved = retainedSnapshot.data;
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
    day.date = w.days[i].date;
    day.highC = w.days[i].high;
    day.lowC = w.days[i].low;
    day.weatherCode = w.days[i].code;
    day.rainChance = w.days[i].rain;
    day.sunshineS = w.days[i].sunshine;
    day.daylightS = w.days[i].daylight;
    const Retained::Sun &sun = w.days[i].sun;
    weather.sun[i] = {sun.rise, sun.set, sun.civil, sun.twilight};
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
    hour.temperature = source.temperature;
    hour.wind = source.wind;
    hour.rain = source.rain;
    hour.code = source.code;
    hour.gust = source.gust;
    hour.dust = source.dust;
    hour.precipitation = source.precipitation;
    hour.uv = source.uv;
    hour.cloud = source.cloud;
    hour.cape = source.cape;
    hour.aqi = source.aqi;
    hour.hasTemperature = source.flags & 1;
    hour.hasWind = source.flags & 2;
    hour.hasRain = source.flags & 4;
    hour.hasCode = source.flags & 8;
  }
  data.pressure = saved.pressure;
  data.events = saved.events;
  if (Retained::outlookValid(saved.outdoor)) data.outdoor = saved.outdoor;
  return true;
}
