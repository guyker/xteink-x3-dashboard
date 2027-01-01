// HTTPS, Wi-Fi and the Open-Meteo, air-quality and Hebcal feeds: fetching and
// parsing them into the dashboard's weather models.
#include "weather_fetch.h"

#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <sys/time.h>
#include <time.h>
#include "config.h"
#include "data_parse.h"
#include "hourly_view.h"
#include "weather_codes.h"

struct HttpResponse {
  String body;
  bool truncated = false;
  bool allocationFailed = false;
  int64_t serverTime = -1;  // From the Date header; sets the clock.
};

static esp_err_t collectHttpData(esp_http_client_event_t *event) {
  if (event->event_id == HTTP_EVENT_ON_HEADER && event->header_key && event->header_value &&
      strcasecmp(event->header_key, "Date") == 0) {
    static_cast<HttpResponse *>(event->user_data)->serverTime =
        Schedule::httpDate(event->header_value);
    return ESP_OK;
  }
  if (event->event_id != HTTP_EVENT_ON_DATA || event->data == nullptr ||
      event->data_len <= 0) {
    return ESP_OK;
  }

  HttpResponse *response = static_cast<HttpResponse *>(event->user_data);
  const size_t remaining = HTTP_BODY_LIMIT - response->body.length();
  const size_t length =
      static_cast<size_t>(event->data_len) < remaining
          ? static_cast<size_t>(event->data_len)
          : remaining;
  if (length > 0) {
    if (!response->body.concat(static_cast<const char *>(event->data), length))
      response->allocationFailed = true;
  }
  if (length < static_cast<size_t>(event->data_len)) response->truncated = true;
  return ESP_OK;
}

// With `setClock`, the reply's Date header sets the clock. Only Open-Meteo is
// trusted for that: CDN-cached replies (Hebcal) carry the original, older date.
// `status`, if given, receives the HTTP status (or -1 if the request failed).
bool fetchUrl(const char *url, String &body, bool setClock,
              int *status) {
  if (status) *status = -1;
  HttpResponse response;
  esp_http_client_config_t config = {};
  config.url = url;
  config.timeout_ms = 15000;
  config.buffer_size = 1024;
  config.buffer_size_tx = 1024;  // The weather request line alone is about 480 bytes.
  config.user_agent = "hello-x3-dashboard/1.0";
  config.user_data = &response;
  config.event_handler = collectHttpData;
  config.max_redirection_count = 3;
  config.crt_bundle_attach = esp_crt_bundle_attach;  // Verifies HTTPS servers.

  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (client == nullptr) {
    Serial.println("HTTP error: client initialization failed.");
    return false;
  }

  const esp_err_t requestResult = esp_http_client_perform(client);
  const int statusCode = esp_http_client_get_status_code(client);
  // perform() also returns ESP_OK when the connection drops mid-body. Without a
  // length or chunked framing, completeness cannot be known; accept such replies.
  const bool complete = esp_http_client_is_complete_data_received(client) ||
                        (!esp_http_client_is_chunked_response(client) &&
                         esp_http_client_get_content_length(client) < 0);
  esp_http_client_cleanup(client);
  if (status && requestResult == ESP_OK) *status = statusCode;
  // The clock schedules refreshes on fixed minutes.
  if (setClock && Schedule::clockValid(response.serverTime)) {
    const timeval now = {static_cast<time_t>(response.serverTime), 0};
    settimeofday(&now, nullptr);
    if (!DeviceProfile::ZONE.covered(response.serverTime))
      Serial.println("Clock warning: outside firmware time-zone data; using the nearest offset.");
  }

  if (requestResult != ESP_OK || statusCode != 200 || response.allocationFailed) {
    Serial.printf("HTTP error: request=%d, status=%d.\n", requestResult,
                  statusCode);
    return false;
  }
  if (response.truncated) {
    Serial.println("HTTP error: response exceeded body limit.");
    return false;
  }
  if (!complete) {
    Serial.println("HTTP error: response ended before the whole body arrived.");
    return false;
  }
  body = std::move(response.body);
  return body.length() > 0;
}

bool connectNetwork() {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    const uint32_t wifiStart = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 30000) {
      delay(500);
    }
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Network error: Wi-Fi connection timed out.");
    return false;
  }
  Serial.println("Wi-Fi connected.");
  return true;
}

static bool extractObject(const String &json, const char *key, String &object) {
  const String keyToken = String("\"") + key + "\"";
  int keyPos = json.indexOf(keyToken);
  if (keyPos < 0) return false;

  const int objectStart = json.indexOf('{', keyPos + keyToken.length());
  if (objectStart < 0) return false;
  const int objectEnd = json.indexOf('}', objectStart);
  if (objectEnd < 0) return false;

  object = json.substring(objectStart, objectEnd + 1);
  return true;
}

static int findValueStart(const String &json, const char *key) {
  const String keyToken = String("\"") + key + "\"";
  const int keyPos = json.indexOf(keyToken);
  if (keyPos < 0) return -1;

  int valueStart = json.indexOf(':', keyPos + keyToken.length());
  if (valueStart < 0) return -1;
  valueStart++;
  while (valueStart < json.length() && isspace(json[valueStart])) valueStart++;
  return valueStart;
}

static bool parseNumber(const String &json, const char *key, float &value) {
  const int valueStart = findValueStart(json, key);
  return valueStart >= 0 && DataParse::number(json.c_str() + valueStart, value);
}

static bool parseArrayNumber(const String &json, const char *key, uint8_t index,
                             float &value) {
  const int valueStart = findValueStart(json, key);
  return valueStart >= 0 &&
      DataParse::arrayNumber(json.c_str() + valueStart, index, value);
}

static bool parseString(const String &json, const char *key, String &value) {
  int valueStart = findValueStart(json, key);
  if (valueStart < 0 || json[valueStart] != '"') return false;

  valueStart++;
  const int valueEnd = json.indexOf('"', valueStart);
  if (valueEnd < 0) return false;
  value = json.substring(valueStart, valueEnd);
  return true;
}

static bool parseArrayString(const String &json, const char *key,
                             uint8_t index, String &value) {
  int valueStart = findValueStart(json, key);
  if (valueStart < 0 || json[valueStart] != '[') return false;
  valueStart++;
  for (uint8_t item = 0; item <= index; item++) {
    while (valueStart < json.length() &&
           (isspace(json[valueStart]) || json[valueStart] == ',')) {
      valueStart++;
    }
    if (strncmp(json.c_str() + valueStart, "null", 4) == 0) {
      if (item == index) return false;
      valueStart += 4;
      continue;
    }
    if (valueStart >= json.length() || json[valueStart] != '"') return false;
    valueStart++;
    const int valueEnd = json.indexOf('"', valueStart);
    if (valueEnd < 0) return false;
    if (item == index) {
      value = json.substring(valueStart, valueEnd);
      return true;
    }
    valueStart = valueEnd + 1;
  }
  return false;
}

static bool validTemperature(float value) { return value >= -100 && value <= 100; }

static bool parseWeather(const String &json, WeatherReport &report) {
  String current, daily;
  if (!extractObject(json, "current", current) ||
      !extractObject(json, "daily", daily)) {
    return false;
  }

  float humidity, code, isDay;
  if (!parseNumber(current, "temperature_2m", report.temperatureC) ||
      !parseNumber(current, "apparent_temperature", report.feelsLikeC) ||
      !parseNumber(current, "relative_humidity_2m", humidity) ||
      !parseNumber(current, "is_day", isDay) ||
      !parseNumber(current, "weather_code", code) ||
      !parseNumber(current, "wind_speed_10m", report.windSpeedKmh) ||
      !parseNumber(current, "wind_direction_10m", report.windDirection) ||
      !parseNumber(current, "precipitation", report.precipitationMm) ||
      !parseString(current, "time", report.observedAt) ||
      DataParse::minuteOf(report.observedAt.c_str()) < 0 ||
      !validTemperature(report.temperatureC) || !validTemperature(report.feelsLikeC) ||
      !HourlyView::validRain(humidity) || !HourlyView::validSpeed(report.windSpeedKmh) ||
      report.windDirection < 0 || report.windDirection > 360 ||
      report.precipitationMm < 0 || !WeatherCodes::lookup(code) ||
      (isDay != 0 && isDay != 1)) {
    return false;
  }
  // Optional: implausible or missing pressure leaves the history unchanged.
  if (!parseNumber(current, "pressure_msl", report.pressureHpa) ||
      !Pressure::plausible(report.pressureHpa))
    report.pressureHpa = NAN;
  auto optional = [&](const char *key, float minimum, float maximum, float &value) {
    if (!parseNumber(current, key, value) || value < minimum || value > maximum) value = NAN;
  };
  optional("wind_gusts_10m", 0, 1000, report.gustKmh);
  optional("dew_point_2m", -100, 100, report.dewPointC);
  optional("wet_bulb_temperature_2m", -100, 100, report.wetBulbC);
  optional("visibility", 0, 1000000, report.visibilityM);
  optional("uv_index", 0, 30, report.uvIndex);
  for (uint8_t i = 0; i < FORECAST_DAYS; i++) {
    ForecastDay &day = report.forecast[i];
    float forecastCode, rain;
    if (!parseArrayString(daily, "time", i, day.date) ||
        !parseArrayNumber(daily, "weather_code", i, forecastCode) ||
        !parseArrayNumber(daily, "temperature_2m_max", i, day.highC) ||
        !parseArrayNumber(daily, "temperature_2m_min", i, day.lowC) ||
        !validTemperature(day.highC) || !validTemperature(day.lowC) ||
        !WeatherCodes::lookup(forecastCode)) {
      return false;
    }
    day.weatherCode = static_cast<int>(forecastCode);
    day.rainChance =
        parseArrayNumber(daily, "precipitation_probability_max", i, rain) &&
                rain >= 0 && rain <= 100
            ? static_cast<int>(lroundf(rain))
            : -1;
    if (!parseArrayNumber(daily, "sunshine_duration", i, day.sunshineS) || day.sunshineS < 0)
      day.sunshineS = NAN;
    if (!parseArrayNumber(daily, "daylight_duration", i, day.daylightS) || day.daylightS <= 0)
      day.daylightS = NAN;
    String sunrise, sunset;
    if (parseArrayString(daily, "sunrise", i, sunrise) &&
        parseArrayString(daily, "sunset", i, sunset))
      report.sun[i] = Timeline::sunDay(day.date.c_str(), sunrise.c_str(), sunset.c_str(),
                                       LOCATION_LATITUDE);
    if (!report.sun[i].available())
      Serial.printf("Weather warning: daylight times unavailable for %s.\n", day.date.c_str());
  }

  report.humidity = static_cast<int>(humidity);
  report.weatherCode = static_cast<int>(code);
  report.isDay = isDay != 0;
  report.highC = report.forecast[0].highC;
  report.lowC = report.forecast[0].lowC;
  return true;
}

static bool parseHourly(const String &json, HourlyReport &report) {
  String hourly;
  if (!extractObject(json, "hourly", hourly)) return false;
  uint8_t missingGusts = 0;
  for (uint8_t i = 0; i < FORECAST_HOURS; i++) {
    HourForecast &hour = report.hours[i];
    if (!parseArrayString(hourly, "time", i, hour.time) ||
        DataParse::minuteOf(hour.time.c_str()) < 0)
      break;
    hour.hasTemperature = parseArrayNumber(hourly, "temperature_2m", i,
                                           hour.temperature) && validTemperature(hour.temperature);
    hour.hasRain = parseArrayNumber(hourly, "precipitation_probability", i,
                                   hour.rain) && HourlyView::validRain(hour.rain);
    hour.hasWind = parseArrayNumber(hourly, "wind_speed_10m", i, hour.wind) &&
                   HourlyView::validSpeed(hour.wind);
    hour.hasCode = parseArrayNumber(hourly, "weather_code", i, hour.code) &&
                   WeatherCodes::lookup(hour.code) != nullptr;
    if (!parseArrayNumber(hourly, "wind_gusts_10m", i, hour.gust) ||
        !HourlyView::validSpeed(hour.gust)) {
      hour.gust = NAN;
      missingGusts++;
    }
    auto optional = [&](const char *key, float minimum, float maximum, float &value) {
      if (!parseArrayNumber(hourly, key, i, value) || !(value >= minimum && value <= maximum))
        value = NAN;
    };
    optional("precipitation", 0, 1000, hour.precipitation);
    optional("uv_index", 0, 30, hour.uv);
    optional("cloud_cover", 0, 100, hour.cloud);
    optional("cape", 0, 20000, hour.cape);
    optional("apparent_temperature", -80, 80, hour.feels);
    optional("relative_humidity_2m", 0, 100, hour.humidity);
    report.count++;
  }
  if (missingGusts > 0)
    Serial.printf("Weather warning: wind gust forecast missing for %u hours.\n", missingGusts);
  return report.count == FORECAST_HOURS;
}

bool fetchWeather(WeatherReport &weather) {
  String response;
  if (!fetchUrl(WEATHER_URL, response, true)) return false;

  WeatherReport updated;
  if (!parseWeather(response, updated)) {
    Serial.println("Weather error: response was missing expected fields.");
    return false;
  }
  updated.available = true;
  weather = updated;
  Serial.printf("Weather: %.1f C, %s, humidity %d%%.\n",
                weather.temperatureC, WeatherCodes::description(weather.weatherCode),
                weather.humidity);
  return true;
}

bool fetchHourly(HourlyReport &hourly) {
  String response;
  if (!fetchUrl(HOURLY_URL, response)) return false;
  HourlyReport updated;
  if (!parseHourly(response, updated)) {
    Serial.println("Weather error: incomplete hourly forecast.");
    return false;
  }
  updated.available = true;
  hourly = updated;
  return true;
}

static void readHourlyAir(const String &response, HourlyReport &report) {
  String hourly, time;
  uint8_t matched = 0;
  if (extractObject(response, "hourly", hourly)) {
    for (uint8_t i = 0; i < FORECAST_HOURS; i++) {
      if (!parseArrayString(hourly, "time", i, time)) continue;
      float dust, aqi;
      const bool hasDust = parseArrayNumber(hourly, "dust", i, dust) && isfinite(dust) && dust >= 0;
      const bool hasAqi = parseArrayNumber(hourly, "us_aqi", i, aqi) && aqi >= 0 && aqi <= 10000;
      for (uint8_t j = 0; j < report.count; j++) {
        HourForecast &hour = report.hours[j];
        if (hour.time != time) continue;
        if (hasDust) {
          if (!isfinite(hour.dust)) matched++;
          hour.dust = dust;
        }
        if (hasAqi) hour.aqi = aqi;
        break;
      }
    }
  }
  if (matched < report.count)
    Serial.printf("Air quality warning: modeled dust matched %u of %u forecast hours.\n",
                  matched, report.count);
}

// Returns whether the current dust value is valid for the weather time; the
// other readings are kept only when their own values are valid for that time.
bool fetchAir(HourlyReport *hourly, const String &weatherTime, bool &dusty,
              AirReport &air) {
  String response, current, time;
  air = {};
  if (!fetchUrl(AIR_QUALITY_URL, response)) {
    Serial.println("Air quality error: feed unavailable.");
    return false;
  }
  if (hourly) readHourlyAir(response, *hourly);
  if (weatherTime.isEmpty()) return false;
  if (!extractObject(response, "current", current) || !parseString(current, "time", time)) {
    Serial.println("Air quality error: current data missing.");
    return false;
  }
  auto currentValue = [&](const char *key, float &value) {
    if (!parseNumber(current, key, value) ||
        !OutdoorActivity::dustIsCurrent(weatherTime.c_str(), time.c_str(), value))
      value = NAN;
  };
  currentValue("us_aqi", air.aqi);
  if (air.aqi > 10000) air.aqi = NAN;
  if (isfinite(air.aqi)) {
    float subindices[Insights::AQI_POLLUTANTS];
    for (uint8_t i = 0; i < Insights::AQI_POLLUTANTS; i++)
      currentValue(Insights::AQI_SUBINDEX_KEYS[i], subindices[i]);
    auto &detail = air.aqiDetail;
    detail.pollutant = Insights::aqiDriver(air.aqi, subindices);
    if (detail.pollutant == Insights::AqiPollutant::Pm25)
      currentValue("pm2_5", detail.particles);
    else if (detail.pollutant == Insights::AqiPollutant::Pm10)
      currentValue("pm10", detail.particles);
  }
  for (uint8_t i = 0; i < Insights::POLLEN_TYPES; i++)
    currentValue(Insights::POLLEN_KEYS[i], air.pollen[i]);
  float dust;
  if (!parseNumber(current, "dust", dust) ||
      !OutdoorActivity::dustIsCurrent(weatherTime.c_str(), time.c_str(), dust)) {
    Serial.println("Air quality error: invalid or mismatched dust data.");
    return false;
  }
  dusty = OutdoorActivity::dustyAt(weatherTime.c_str(), time.c_str(), dust);
  Serial.printf("Air quality: modeled dust %.1f ug/m3, US AQI %.0f at %s.\n", dust, air.aqi,
                time.c_str());
  return true;
}

// Fetches the next week's Jewish and Israeli days once per local date. On failure
// the previous list stays; it still covers today if fetched within the week.
void fetchEvents(const WeatherReport &weather, Calendar::Events &events) {
  if (!weather.available || weather.observedAt.length() < 10) return;
  char today[Calendar::DATE], end[Calendar::DATE];
  weather.observedAt.substring(0, 10).toCharArray(today, sizeof(today));
  if (!strcmp(events.fetchedFor, today) ||
      !Calendar::addDays(today, EVENT_DAYS - 1, end, sizeof(end)))
    return;
  char url[200];
  snprintf(url, sizeof(url), HEBCAL_URL, today, end);
  String body;
  if (!fetchUrl(url, body)) return;
  if (!Calendar::parseHebcal(body.c_str(), today, events))
    Serial.println("Hebcal error: unexpected response.");
}
