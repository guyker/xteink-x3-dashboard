#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSans12pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <EInkDisplay.h>
#include <XteinkDetect.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_http_client.h>
#include <esp_crt_bundle.h>
#include <esp_sleep.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <freertos/queue.h>
#include <math.h>
#include <sys/time.h>
#include <time.h>
#include "navigation.h"
#include "battery.h"
#include "calendar_events.h"
#include "data_parse.h"
#include "event_icons.h"
#include "hebrew_font.h"
#include "large_digits.h"
#include "insights.h"
#include "hourly_view.h"
#include "landscape.h"
#include "moon.h"
#include "outdoor_activity.h"
#include "pressure_history.h"
#include "retained_dashboard.h"
#include "retained_value.h"
#include "schedule.h"
#include "sport.h"
#include "sport_view.h"
#include "surf.h"
#include "surf_view.h"
#include "trends.h"
#include "trends_view.h"
#include "wake_plan.h"
#include "timeline.h"
#include "weekend.h"
#include "weather_codes.h"

// Xteink X3 panel (792x528 glass), pins from the eink-qemu X3 machine.
static const int PIN_CS = 21, PIN_DC = 4, PIN_RST = 5, PIN_BUSY = 6;
static const int PIN_SCK = 8, PIN_MOSI = 10, PIN_POWER = 3;
// BQ27220 fuel gauge bus, shared with the DS3231 RTC and QMI8658 IMU.
static const int PIN_I2C_SDA = 20, PIN_I2C_SCL = 0;
// GPIO13 is the X4 battery latch; the pinned FreeInk profile calls it the X3
// SD-card power switch. One X3 timer-woke on battery with it held HIGH through
// sleep, but no hold-off control run has isolated it as the cause yet.
static const gpio_num_t PIN_POWER_HOLD = GPIO_NUM_13;
static const int GLASS_W = 792, GLASS_H = 528;
static const int W = Landscape::WIDTH, H = Landscape::HEIGHT;

static const uint8_t FORECAST_DAYS = 7;
static const uint8_t DISPLAYED_DAYS = 2;  // Day cards after today.
static const uint8_t FORECAST_HOURS = 24;
#ifndef X3_SLEEP_SECONDS
#define X3_SLEEP_SECONDS 900
#endif
// 1: experimentally keep GPIO13 HIGH from boot through deep sleep.
#ifndef X3_HOLD_POWER_IN_SLEEP
#define X3_HOLD_POWER_IN_SLEEP 0
#endif
#ifndef X3_INTERACTIVE_IDLE_MS
#define X3_INTERACTIVE_IDLE_MS 30000
#endif
// 1: a Power wake refreshes every dashboard, ignoring paused periods;
// 0: it shows the retained data and leaves updates to the timer.
#ifndef X3_REFRESH_ON_POWER
#define X3_REFRESH_ON_POWER 0
#endif
// 0: the device is turned counter-clockwise from portrait; 1: clockwise.
#ifndef X3_ROTATE_CLOCKWISE
#define X3_ROTATE_CLOCKWISE 0
#endif
static_assert(X3_SLEEP_SECONDS > 0, "Sleep interval must be positive");
#include "wifi_config.h"
static const char *LOCATION = "KFAR SABA";
static constexpr float LOCATION_LATITUDE = 32.175f;
static constexpr float LOCATION_LONGITUDE = 34.907f;
static const char *WEATHER_URL =
    "https://api.open-meteo.com/v1/forecast?latitude=32.175&longitude=34.907"
    "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,"
    "precipitation,weather_code,wind_speed_10m,wind_direction_10m,pressure_msl,"
    "wind_gusts_10m,dew_point_2m,wet_bulb_temperature_2m,visibility,uv_index"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min,"
    "precipitation_probability_max,sunrise,sunset,sunshine_duration,daylight_duration"
    "&forecast_days=7&timezone=Asia%2FJerusalem";
static const char *HOURLY_URL =
    "https://api.open-meteo.com/v1/forecast?latitude=32.175&longitude=34.907"
    "&hourly=temperature_2m,precipitation_probability,weather_code,wind_speed_10m,wind_gusts_10m,"
    "precipitation,uv_index,cloud_cover,cape"
    "&forecast_hours=24&timezone=Asia%2FJerusalem";
static const char *AIR_QUALITY_URL =
    "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=32.175&longitude=34.907"
    "&current=dust,us_aqi,olive_pollen,grass_pollen,birch_pollen,alder_pollen,mugwort_pollen,"
    "ragweed_pollen&hourly=dust,us_aqi&forecast_hours=24&timezone=Asia%2FJerusalem";
static const size_t HTTP_BODY_LIMIT = 24576;
// Hebcal Jewish calendar API over HTTPS (Israel schedule; content CC BY 4.0, Hebcal.com):
// major, minor and modern holidays, minor fasts, Rosh Chodesh and Hebrew dates.
// Its text is drawn on the header, so it is fetched authenticated.
static const char *HEBCAL_URL =
    "https://www.hebcal.com/hebcal?v=1&cfg=json&maj=on&min=on&mod=on&nx=on&mf=on&i=on"
    "&d=on&leyning=off&start=%s&end=%s";
static constexpr int EVENT_DAYS = Calendar::DATE_DAYS;  // Covers days without a fetch.
// ATP digest for the Sport dashboard, built by tools/tennis_digest.py and
// published by .github/workflows/tennis-digest.yml.
#ifndef X3_SPORT_URL
#define X3_SPORT_URL "https://guyker.github.io/xteink-x3-dashboard/tennis.json"
#endif
// Surf digest for the Surf dashboard, built by tools/surf_digest.py and
// published by the same workflow.
#ifndef X3_SURF_URL
#define X3_SURF_URL "https://guyker.github.io/xteink-x3-dashboard/surf.json"
#endif
// Trends digest for the Trends dashboard, built by tools/trends_digest.py and
// published by the same workflow.
#ifndef X3_TRENDS_URL
#define X3_TRENDS_URL "https://guyker.github.io/xteink-x3-dashboard/trends.json"
#endif

class PanelCanvas : public GFXcanvas1 {
 public:
  PanelCanvas() : GFXcanvas1(W, H, false) {}
  void useBuffer(uint8_t *frame) { buffer = frame; }
};

static EInkDisplay panel(PIN_SCK, PIN_MOSI, PIN_CS, PIN_DC, PIN_RST, PIN_BUSY);
static PanelCanvas canvas;

struct ForecastDay {
  String date;
  float highC = 0;
  float lowC = 0;
  int weatherCode = 0;
  int rainChance = -1;
  float sunshineS = NAN;
  float daylightS = NAN;
};

struct WeatherReport {
  float temperatureC = 0;
  float feelsLikeC = 0;
  float highC = 0;
  float lowC = 0;
  float windSpeedKmh = 0;
  float windDirection = 0;
  float precipitationMm = 0;
  float pressureHpa = NAN;  // Current sea-level pressure; NAN if missing.
  // Optional current values used for warnings and metrics; NAN if missing.
  float gustKmh = NAN;
  float dewPointC = NAN;
  float wetBulbC = NAN;
  float visibilityM = NAN;
  float uvIndex = NAN;
  int humidity = 0;
  int weatherCode = 0;
  bool isDay = true;
  String observedAt;
  String fetchedAt;  // Local time of the last successful weather fetch.
  ForecastDay forecast[FORECAST_DAYS];
  Timeline::SunDay sun[FORECAST_DAYS];
  bool available = false;
  bool stale = false;
};

struct HourForecast {
  String time;
  float temperature = 0;
  float wind = 0;
  float rain = 0;
  float code = 0;
  float gust = NAN;
  float dust = NAN;
  float precipitation = NAN;  // mm in the hour ending at `time`.
  float uv = NAN;
  float cloud = NAN;          // Cover, %.
  float cape = NAN;
  float aqi = NAN;            // US AQI.
  bool hasTemperature = false;
  bool hasWind = false;
  bool hasRain = false;
  bool hasCode = false;
};

struct HourlyReport {
  HourForecast hours[FORECAST_HOURS];
  uint8_t count = 0;
  bool available = false;
  bool stale = false;
};

// Current air quality; values are NAN unless valid for the weather time.
struct AirReport {
  float aqi = NAN;  // US AQI.
  float pollen[Insights::POLLEN_TYPES] = {NAN, NAN, NAN, NAN, NAN, NAN};
};

// Outcome of the latest refresh attempt and, after a failure, the next retry:
// Unix time when the clock is set, else the delay in seconds.
struct FetchStatus {
  Schedule::Status status = Schedule::Status::Ok;
  int64_t retryAt = -1;
  uint32_t retryIn = 0;
};

struct FeedProblems {
  Sport::Problem sport = Sport::Problem::NotTried;
  Sport::Problem surf = Sport::Problem::NotTried;
  Sport::Problem trends = Sport::Problem::NotTried;
};

struct WeatherFetchTime {
  char local[17];
};

struct Dashboard {
  WeatherReport weather;
  HourlyReport hourly;
  AirReport air;
  OutdoorActivity::Outlook outdoor;  // Latest next-hour verdict, retained across sleep.
  Pressure::History pressure = {};    // Recorded on the device across sleep.
  Calendar::Events events = {};       // Hebcal days, fetched once a day.
  Battery::Reading battery;           // Read from the gauge on every boot.
  FetchStatus fetch;                  // Kept across sleep in fetchState.
  Sport::Report sport = {};           // ATP digest, fetched about hourly.
  Surf::Report surf = {};             // Surf digest, fetched about hourly.
  Trends::Report trends = {};         // Google and Bluesky digest, fetched about hourly.
  FeedProblems feedProblems;
};

static Dashboard dashboard;
static Dashboard refreshData;
// No initialization on reset: the checksum guards the retained RTC contents.
RTC_NOINIT_ATTR static Retained::Snapshot retainedSnapshot;
RTC_NOINIT_ATTR static RetainedValue::Snapshot<WeatherFetchTime> weatherFetchSnapshot;
RTC_NOINIT_ATTR static Sport::Snapshot sportSnapshot;
RTC_NOINIT_ATTR static Surf::Snapshot surfSnapshot;
RTC_NOINIT_ATTR static RetainedValue::Snapshot<Trends::Report> trendsSnapshot;
RTC_NOINIT_ATTR static RetainedValue::Snapshot<FeedProblems> feedProblemsSnapshot;
// The view last shown, so every deep-sleep wake returns to it.
RTC_NOINIT_ATTR static RetainedValue::Snapshot<Navigation::State> navigationSnapshot;
// Refresh outcome and consecutive failures; reset on power-up, kept across sleep.
RTC_DATA_ATTR static FetchStatus fetchState;
RTC_DATA_ATTR static uint8_t fetchFailures = 0;
// Local time minus UTC in minutes; published under dashboardMutex.
RTC_DATA_ATTR static int scheduleOffset = 120;
static SemaphoreHandle_t dashboardMutex;
static Navigation::State navigation;
static Navigation::State shownNavigation;
static bool hasShownNavigation = false;
static Navigation::Debouncer primaryButton, secondaryButton;
static QueueHandle_t buttonQueue;
static bool redrawPending = true;
static uint32_t dashboardGeneration = 0;
static uint32_t renderedGeneration = 0;
static bool refreshComplete = false;
static bool interactiveSession = false;
static bool forceRefresh = false;  // Boot or Power: fetch every dashboard now.
static uint32_t lastInteractionMillis = 0;
static uint32_t lastSleepErrorMillis = 0;
static bool sleepError = false;
static constexpr uint32_t DISPLAY_RETRY_MS = 5000;
static constexpr uint8_t MAX_DISPLAY_FAILURES = 2;
static uint8_t displayFailures = 0;
static uint32_t lastDisplayFailureMillis = 0;

static void saveRetainedDashboard(const Dashboard &data) {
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
    source.time.toCharArray(hour.time, sizeof(hour.time));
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
  for (const Retained::Hour &hour : data.hourly.hours)
    if (!memchr(hour.time, '\0', sizeof(hour.time))) return false;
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

// Diagnostic: RTC fast memory (8 KB at 0x50000000), copied at the start of setup.
static const uintptr_t RTC_MEMORY_START = 0x50000000;
static const size_t RTC_MEMORY_SIZE = 0x2000;
static uint8_t rtcAtSetup[RTC_MEMORY_SIZE];

static void dumpRtcMemory(const char *phase, const uint8_t *bytes) {
  static const char HEX_DIGITS[] = "0123456789abcdef";
  char line[80];
  for (size_t offset = 0; offset < RTC_MEMORY_SIZE; offset += 32) {
    int length = snprintf(line, sizeof(line), "RTC %s %04x ", phase,
                          static_cast<unsigned>(offset));
    for (size_t i = 0; i < 32; i++) {
      line[length++] = HEX_DIGITS[bytes[offset + i] >> 4];
      line[length++] = HEX_DIGITS[bytes[offset + i] & 15];
    }
    line[length] = '\0';
    Serial.println(line);
  }
}

static bool restoreRetainedDashboard(Dashboard &data) {
  // Diagnostic: report which check rejects the snapshot.
  const size_t dataOffset =
      reinterpret_cast<uintptr_t>(&retainedSnapshot.data) - RTC_MEMORY_START;
  const uint32_t computedAtSetup = Retained::checksum(
      *reinterpret_cast<const Retained::Data *>(rtcAtSetup + dataOffset));
  Serial.printf("Retained check at setup start: computed %08lx; snapshot at %08lx.\n",
                static_cast<unsigned long>(computedAtSetup),
                static_cast<unsigned long>(reinterpret_cast<uintptr_t>(&retainedSnapshot)));
  dumpRtcMemory("wake", rtcAtSetup);
  const uint32_t computed = Retained::checksum(retainedSnapshot.data);
  const bool stringsOk = retainedStringsValid(retainedSnapshot.data);
  Serial.printf("Retained check: magic %08lx (expected %08lx), checksum %08lx (computed %08lx), "
                "strings %s.\n",
                static_cast<unsigned long>(retainedSnapshot.magic),
                static_cast<unsigned long>(Retained::MAGIC),
                static_cast<unsigned long>(retainedSnapshot.checksum),
                static_cast<unsigned long>(computed), stringsOk ? "valid" : "invalid");
  if (!Retained::valid(retainedSnapshot) || !stringsOk) return false;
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
    hour.time = source.time;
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
static bool fetchUrl(const char *url, String &body, bool setClock = false,
                     int *status = nullptr) {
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
  esp_http_client_cleanup(client);
  if (status && requestResult == ESP_OK) *status = statusCode;
  // The clock schedules refreshes on fixed minutes.
  if (setClock && Schedule::clockValid(response.serverTime)) {
    const timeval now = {static_cast<time_t>(response.serverTime), 0};
    settimeofday(&now, nullptr);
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
  body = response.body;
  return body.length() > 0;
}

static bool connectNetwork() {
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
    report.count++;
  }
  if (missingGusts > 0)
    Serial.printf("Weather warning: wind gust forecast missing for %u hours.\n", missingGusts);
  return report.count == FORECAST_HOURS;
}

static bool fetchWeather(WeatherReport &weather) {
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

static bool fetchHourly(HourlyReport &hourly) {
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

// Returns whether the current dust value is valid for the weather time; AQI and
// pollen are kept only when their own values are valid for that time too.
static bool fetchAir(HourlyReport *hourly, const String &weatherTime, bool &dusty,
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
static void fetchEvents(const WeatherReport &weather, Calendar::Events &events) {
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

static OutdoorActivity::Outlook outdoorOutlook(const Dashboard &data) {
  const WeatherReport &weather = data.weather;
  OutdoorActivity::Window window(weather.observedAt.c_str());
  for (uint8_t i = 0; i < data.hourly.count; i++) {
    const HourForecast &hour = data.hourly.hours[i];
    window.add(hour.time.c_str(), {
        hour.hasTemperature ? hour.temperature : NAN,
        hour.hasWind ? hour.wind : NAN,
        hour.hasRain ? hour.rain : NAN,
        hour.hasCode ? hour.code : NAN,
    });
  }
  return OutdoorActivity::assess(window, weather.temperatureC, weather.feelsLikeC,
                                weather.windSpeedKmh, weather.precipitationMm,
                                weather.weatherCode);
}

static const char *weekdayName(const String &date) {
  static const char *days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  const int day = date.length() >= 10 ? DataParse::weekday(date.c_str()) : -1;
  return day < 0 ? "---" : days[day];
}

// "Thu 24 Dec" from an ISO timestamp.
static String longDate(const String &timestamp) {
  static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (timestamp.length() < 10) return "";
  const int month = timestamp.substring(5, 7).toInt();
  if (month < 1 || month > 12) return "";
  return String(weekdayName(timestamp)) + " " +
         String(timestamp.substring(8, 10).toInt()) + " " + months[month - 1];
}

// --- Drawing ---------------------------------------------------------------

enum class Align : uint8_t { Left, Center, Right };

static int16_t textWidth(const String &text, const GFXfont *font, uint8_t size = 1) {
  canvas.setFont(font);
  canvas.setTextSize(size);
  int16_t x1, y1;
  uint16_t w, h;
  canvas.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  return x1 + w;
}

static int16_t alignedX(int16_t x, int16_t width, Align align) {
  return align == Align::Left ? x : align == Align::Center ? x - width / 2 : x - width;
}

// Draws text with its baseline at y; returns the x after the text.
static int16_t drawText(const String &text, int16_t x, int16_t y,
                        const GFXfont *font, Align align = Align::Left,
                        uint8_t size = 1, uint16_t color = 0) {
  const int16_t width = textWidth(text, font, size);
  const int16_t left = alignedX(x, width, align);
  canvas.setTextColor(color);
  canvas.setCursor(left, y);
  canvas.print(text);
  return canvas.getCursorX();
}

static int16_t capHeight(const GFXfont *font, uint8_t size) {
  canvas.setFont(font);
  canvas.setTextSize(size);
  int16_t x1, y1;
  uint16_t w, h;
  canvas.getTextBounds("8", 0, 0, &x1, &y1, &w, &h);
  return -y1;
}

static constexpr int16_t degreeGap(int16_t ring) { return ring / 2 + 2; }

// A whole-degree temperature with a drawn degree ring (the fonts are ASCII only).
static int16_t drawTemperature(float celsius, int16_t x, int16_t y,
                               const GFXfont *font, Align align = Align::Left,
                               uint8_t size = 1, int16_t ring = 4) {
  const String digits = String(static_cast<long>(lroundf(celsius)));
  const int16_t digitWidth = textWidth(digits, font, size);
  const int16_t gap = degreeGap(ring);
  const int16_t width = digitWidth + gap + ring * 2;
  const int16_t left = alignedX(x, width, align);
  drawText(digits, left, y, font, Align::Left, size);
  const int16_t cx = left + digitWidth + gap + ring, cy = y - capHeight(font, size) + ring;
  const int16_t thickness = ring >= 6 ? ring / 3 : 1;
  for (int16_t t = 0; t <= thickness; t++) canvas.drawCircle(cx, cy, ring - t, 0);
  return left + width;
}

static void thickLine(float x0, float y0, float x1, float y1, float width,
                      uint16_t color = 0) {
  const float dx = x1 - x0, dy = y1 - y0;
  const float length = sqrtf(dx * dx + dy * dy);
  const float r = width / 2;
  if (length < 0.5f) {
    canvas.fillCircle(lroundf(x0), lroundf(y0), lroundf(r), color);
    return;
  }
  const float nx = -dy / length * r, ny = dx / length * r;
  canvas.fillTriangle(lroundf(x0 + nx), lroundf(y0 + ny), lroundf(x1 + nx),
                      lroundf(y1 + ny), lroundf(x1 - nx), lroundf(y1 - ny), color);
  canvas.fillTriangle(lroundf(x0 + nx), lroundf(y0 + ny), lroundf(x1 - nx),
                      lroundf(y1 - ny), lroundf(x0 - nx), lroundf(y0 - ny), color);
  canvas.fillCircle(lroundf(x0), lroundf(y0), lroundf(r), color);
  canvas.fillCircle(lroundf(x1), lroundf(y1), lroundf(r), color);
}

// Icons are designed on a 24x24 grid and scaled to `size` pixels.
struct IconGrid {
  int16_t x, y;
  float s;
  int16_t px(float u) const { return x + lroundf(u * s); }
  int16_t py(float v) const { return y + lroundf(v * s); }
  int16_t len(float u) const { return max<int16_t>(1, lroundf(u * s)); }
};

static void drawSun(const IconGrid &g, float cx, float cy, float r) {
  canvas.fillCircle(g.px(cx), g.py(cy), g.len(r), 0);
  const float width = max(2.0f, r * 0.38f * g.s);
  for (uint8_t i = 0; i < 8; i++) {
    const float a = i * PI / 4;
    const float c = cosf(a), s = sinf(a);
    thickLine(g.x + (cx + c * r * 1.5f) * g.s, g.y + (cy + s * r * 1.5f) * g.s,
              g.x + (cx + c * r * 2.05f) * g.s, g.y + (cy + s * r * 2.05f) * g.s,
              width);
  }
}

static void drawMoon(const IconGrid &g, float cx, float cy, float r) {
  canvas.fillCircle(g.px(cx), g.py(cy), g.len(r), 0);
  canvas.fillCircle(g.px(cx + r * 0.5f), g.py(cy - r * 0.35f), g.len(r * 0.82f), 1);
}

static void cloudShape(const IconGrid &g, float dy, float grow, uint16_t color) {
  canvas.fillCircle(g.px(8), g.py(13.5f + dy), g.len(4.5f + grow), color);
  canvas.fillCircle(g.px(13.5f), g.py(10.5f + dy), g.len(6 + grow), color);
  canvas.fillCircle(g.px(18.5f), g.py(13.5f + dy), g.len(4.2f + grow), color);
  canvas.fillRoundRect(g.px(3.5f - grow), g.py(13.5f + dy - grow),
                       g.len(18.5f + grow * 2), g.len(5.5f + grow * 2),
                       g.len(2.75f + grow), color);
}

static void drawCloud(const IconGrid &g, float dy) {
  cloudShape(g, dy, 1.3f, 1);  // white halo separates the cloud from the sun
  cloudShape(g, dy, 0, 0);
}

static void drawWeatherIcon(WeatherCodes::Family family, bool isDay, int16_t x, int16_t y,
                            int16_t size, WeatherCodes::Severity severity = WeatherCodes::Severity::Moderate,
                            bool freezing = false, WeatherCodes::Hail hail = WeatherCodes::Hail::None) {
  using namespace WeatherCodes;
  const IconGrid g = {x, y, size / 24.0f};
  const bool detailed = size >= 36;
  const bool heavy = detailed && severity == Severity::Heavy;
  const auto pellet = [&](float u, float v, float r) {
    canvas.fillCircle(g.px(u), g.py(v), g.len(r), 0);
  };
  const auto crystal = [&](float u, float v) {
    for (float slope : {-0.58f, 0.58f})
      thickLine(g.px(u - 2), g.py(v - 2 * slope), g.px(u + 2), g.py(v + 2 * slope), g.len(0.8f));
    thickLine(g.px(u), g.py(v - 2), g.px(u), g.py(v + 2), g.len(0.8f));
  };
  if (family == Family::Clear) {
    if (isDay) drawSun(g, 12, 12, 5);
    else drawMoon(g, 12, 12, 8);
    return;
  }
  if (family == Family::Fog) {
    cloudShape(g, -4, 0, 0);
    const float bars[][2] = {{3, 21}, {5, 19}, {3, 21}};
    for (uint8_t i = 0; i < (freezing && detailed ? 2 : 3); i++)
      thickLine(g.x + bars[i][0] * g.s, g.y + (17.5f + i * 3) * g.s,
                g.x + bars[i][1] * g.s, g.y + (17.5f + i * 3) * g.s, max(1.5f, 1.5f * g.s));
    if (freezing && detailed) crystal(19, 21);
    return;
  }
  const bool rain = isRain(family), drizzle = family == Family::Drizzle;
  const bool snow = isSnow(family), storm = family == Family::Thunderstorm;
  const bool showers = family == Family::RainShowers || family == Family::SnowShowers;
  const float dy = rain || drizzle || snow || storm ? -4 : 0;
  if (family == Family::MainlyClear) {
    if (isDay) drawSun(g, 9.5f, 9.5f, 4.2f);
    else drawMoon(g, 10, 10, 7);
    drawCloud({static_cast<int16_t>(g.px(9)), static_cast<int16_t>(g.py(10.5f)),
               g.s * 0.6f}, 0);
    return;
  }
  if (family == Family::PartlyCloudy) {
    if (isDay) drawSun(g, 8, 7.5f, 3.4f);
    else drawMoon(g, 8, 7, 5);
  }
  drawCloud(g, family == Family::PartlyCloudy ? 2 : dy);
  if (rain || drizzle) {
    if (freezing && detailed) crystal(20.5f, 20.5f);
    const int count = freezing && detailed ? 2 : heavy ? 4 : 3;
    for (int i = 0; i < count; ++i) {
      const float u = 6.5f + 4 * i, v = showers && i % 2 ? 19 : 17;
      if (drizzle) pellet(u, v + 3, heavy ? 1.3f : 0.9f);
      else thickLine(g.px(u + 2), g.py(v), g.px(u), g.py(v + 4),
                     g.len(heavy ? 2 : 1.4f));
    }
  } else if (snow) {
    for (int i = 0; i < (heavy ? 4 : 3); ++i) {
      const float u = 6 + 4.5f * i, v = showers && i % 2 ? 21 : 18;
      if (family == Family::SnowGrains || !detailed) pellet(u, v, 1.2f);
      else crystal(u, v);
    }
  } else if (storm) {
    canvas.fillTriangle(g.px(14), g.py(16), g.px(9.5f), g.py(21), g.px(13), g.py(21), 0);
    canvas.fillTriangle(g.px(11.5f), g.py(19.5f), g.px(15.5f), g.py(19.5f),
                        g.px(10.5f), g.py(23), 0);
    if (heavy) {
      canvas.fillTriangle(g.px(6), g.py(16), g.px(3), g.py(20), g.px(6), g.py(19), 0);
      canvas.fillTriangle(g.px(5), g.py(19), g.px(8), g.py(19), g.px(4), g.py(23), 0);
    }
    if (detailed && hail != Hail::None) {
      pellet(18, 19, hail == Hail::Heavy ? 1.5f : 1.0f);
      pellet(21, 22, hail == Hail::Heavy ? 1.5f : 1.0f);
    }
  }
}

static void drawWeatherIcon(int code, bool isDay, int16_t x, int16_t y, int16_t size) {
  if (const auto *condition = WeatherCodes::lookup(code))
    drawWeatherIcon(condition->family, isDay, x, y, size, condition->severity,
                    condition->freezing, condition->hail);
}

static int utcOffset(const WeatherReport &weather, int64_t local);

// Wi-Fi arcs with a slash, about 22 px wide; (x, y) is the dot at the bottom centre.
static void drawNoWifi(int16_t x, int16_t y) {
  for (int16_t dy = -16; dy <= 0; dy++)
    for (int16_t dx = -16; dx <= 16; dx++) {
      const int16_t d2 = dx * dx + dy * dy;
      if (abs(dx) > -dy) continue;  // Keep the 90 degree wedge above the dot.
      for (int16_t r : {6, 11, 16})
        if (d2 >= (r - 2) * (r - 2) && d2 <= r * r) canvas.drawPixel(x + dx, y + dy, 0);
    }
  canvas.fillCircle(x, y - 1, 2, 0);
  thickLine(x - 12, y - 16, x + 10, y + 2, 5, 1);
  thickLine(x - 12, y - 16, x + 10, y + 2, 2, 0);
}

// A filled cloud with a white cross, about 26 px wide; (x, y) is its top-left.
static void drawNoData(int16_t x, int16_t y) {
  canvas.fillCircle(x + 7, y + 10, 6, 0);
  canvas.fillCircle(x + 13, y + 7, 7, 0);
  canvas.fillCircle(x + 19, y + 10, 6, 0);
  canvas.fillRect(x + 7, y + 10, 13, 7, 0);
  thickLine(x + 10, y + 7, x + 16, y + 13, 2, 1);
  thickLine(x + 16, y + 7, x + 10, y + 13, 2, 1);
}

// Header text after a failed refresh: "No Wi-Fi, retry 12:05" with its icon,
// right-aligned at `right`. Returns its left edge.
static int16_t drawFetchStatus(const FetchStatus &fetch, const WeatherReport &weather,
                               int16_t right, int16_t baseline) {
  const bool network = fetch.status == Schedule::Status::NoNetwork;
  String text = network ? "No Wi-Fi, retry " :
      fetch.status == Schedule::Status::WorkerUnavailable ? "Refresh unavailable, retry " :
                                                           "No data, retry ";
  if (fetch.retryAt > 0) {
    // The offset on the retry's own day, which can differ across a DST change.
    const int64_t utc = fetch.retryAt / 60;
    const int64_t local = utc + utcOffset(weather, utc + scheduleOffset);
    char clock[6];
    snprintf(clock, sizeof(clock), "%02d:%02d", static_cast<int>(local / 60 % 24),
             static_cast<int>(local % 60));
    text += clock;
  } else {
    text += "in " + String((fetch.retryIn + 59) / 60) + " min";
  }
  const int16_t textLeft = right - textWidth(text, &FreeSans12pt7b);
  drawText(text, right, baseline, &FreeSans12pt7b, Align::Right);
  if (network) drawNoWifi(textLeft - 18, baseline + 1);
  else drawNoData(textLeft - 32, baseline - 17);
  return textLeft - 34;
}

static void drawStaleBadge(int16_t right, int16_t baseline) {
  const String label = "OFFLINE - LAST DATA";
  const int16_t width = textWidth(label, &FreeSansBold9pt7b) + 20;
  canvas.fillRoundRect(right - width, baseline - 17, width, 24, 12, 0);
  drawText(label, right - 10, baseline, &FreeSansBold9pt7b, Align::Right, 1, 1);
}

// Sunlit part white, shadow black, lit limb on the right while waxing
// (as seen from the northern hemisphere).
static void drawMoonDisc(int16_t cx, int16_t cy, int16_t r, const Moon::Phase &phase) {
  for (int16_t dy = -r; dy <= r; dy++) {
    const float limb = sqrtf(static_cast<float>(r * r - dy * dy));
    const float terminator = limb * (1 - 2 * phase.illuminated);
    for (int16_t dx = -r; dx <= r; dx++) {
      if (dx * dx + dy * dy > r * r) continue;
      const float x = phase.waxing ? dx : -dx;
      if (x + 0.5f <= terminator) canvas.drawPixel(cx + dx, cy + dy, 0);
    }
  }
  canvas.drawCircle(cx, cy, r, 0);
  canvas.drawCircle(cx, cy, r - 1, 0);
}

// Local-to-UTC offset in minutes (DST included) from the forecast day of
// `local`, else any forecast day; Israel standard time without sun data.
static int utcOffset(const WeatherReport &weather, int64_t local) {
  const Timeline::SunDay *day = Timeline::sunDayAt(weather.sun, FORECAST_DAYS, local);
  for (uint8_t i = 0; !day && i < FORECAST_DAYS; i++)
    if (weather.sun[i].available()) day = &weather.sun[i];
  return day ? Timeline::utcOffsetMinutes(*day, LOCATION_LONGITUDE) : 120;
}

// Text for a calendar event: Hebrew for Jewish and Israeli days, else English.
static void eventText(const Calendar::Event &event, String &text, const GFXfont *&font) {
  if (event.hebrew[0]) {
    text = event.hebrew;
    font = &HebrewSans;
  } else {
    text = event.title;
    font = &FreeSans12pt7b;
  }
}

// --- Weekend icons ------------------------------------------------------------
// Friday and Saturday get a header glyph for the part of the day. The set is
// chosen at build time with X3_WEEKEND_ICON_SET (1-4); 0 disables the icons.
#ifndef X3_WEEKEND_ICON_SET
#define X3_WEEKEND_ICON_SET 1
#endif

enum class WeekendGlyph : uint8_t {
  None, Dawn, Sunset, Sun, Candles, Cup, Stars, Book, Challah, Havdalah, Coffee, Lamp, Twilight
};
static constexpr int16_t WEEKEND_GLYPH = 26;

static WeekendGlyph weekendGlyph(Weekend::Phase phase) {
  using G = WeekendGlyph;
  // Rows: Friday day, Friday evening, Shabbat, Saturday night.
  static const G sets[][4] = {
      {G::Dawn, G::Candles, G::Cup, G::Stars},        // 1 Shabbat rhythm
      {G::Book, G::Candles, G::Challah, G::Havdalah}, // 2 Table and tradition
      {G::Dawn, G::Sunset, G::Sun, G::Stars},         // 3 Sky clock
      {G::Coffee, G::Lamp, G::Book, G::Twilight},     // 4 Slow weekend
  };
  constexpr int set = X3_WEEKEND_ICON_SET;
  static_assert(set >= 0 && set <= 4, "X3_WEEKEND_ICON_SET must be 0-4");
  if (set == 0 || phase == Weekend::Phase::None) return G::None;
  return sets[set > 0 ? set - 1 : 0][static_cast<uint8_t>(phase) - 1];
}

static void drawSparkle(int16_t x, int16_t y, int16_t r) {
  canvas.fillTriangle(x, y - r, x - 2, y, x + 2, y, 0);
  canvas.fillTriangle(x, y + r, x - 2, y, x + 2, y, 0);
  canvas.fillTriangle(x - r, y, x, y - 2, x, y + 2, 0);
  canvas.fillTriangle(x + r, y, x, y - 2, x, y + 2, 0);
}

static void drawFlame(int16_t x, int16_t base, int16_t height) {
  canvas.fillCircle(x, base - 2, 2, 0);
  canvas.fillTriangle(x - 2, base - 2, x + 2, base - 2, x, base - height, 0);
}

// A horizon with the upper half of the sun; rays above, or an arrow below for sunset.
static void drawHorizonSun(int16_t cx, int16_t cy, bool setting) {
  const int16_t horizon = cy + 5;
  canvas.fillCircle(cx, horizon, 7, 0);
  canvas.fillRect(cx - 8, horizon + 1, 17, 8, 1);
  canvas.fillRect(cx - 12, horizon + 1, 25, 2, 0);
  for (int i = 0; i < 5; i++) {
    const float a = PI * (1.0f + i / 4.0f);
    thickLine(cx + cosf(a) * 10, horizon + sinf(a) * 10, cx + cosf(a) * 13,
              horizon + sinf(a) * 13, 2);
  }
  if (setting) canvas.fillTriangle(cx - 4, horizon + 6, cx + 4, horizon + 6, cx, horizon + 10, 0);
}

static void drawOpenBook(int16_t cx, int16_t cy) {
  for (int16_t side : {-1, 1}) {
    const int16_t outer = cx + side * 12;
    thickLine(cx, cy - 6, outer, cy - 8, 2);
    thickLine(outer, cy - 8, outer, cy + 7, 2);
    thickLine(outer, cy + 7, cx, cy + 9, 2);
    for (int16_t row = 0; row < 3; row++)
      canvas.drawLine(cx + side * 3, cy - 3 + row * 4, cx + side * 9, cy - 4 + row * 4, 0);
  }
  thickLine(cx, cy - 6, cx, cy + 9, 2);
}

static void drawWeekendGlyph(WeekendGlyph glyph, int16_t cx, int16_t cy) {
  using G = WeekendGlyph;
  switch (glyph) {
    case G::Dawn: drawHorizonSun(cx, cy, false); break;
    case G::Sunset: drawHorizonSun(cx, cy, true); break;
    case G::Sun:
      canvas.fillCircle(cx, cy, 6, 0);
      for (int i = 0; i < 8; i++) {
        const float a = PI * i / 4;
        thickLine(cx + cosf(a) * 9, cy + sinf(a) * 9, cx + cosf(a) * 12, cy + sinf(a) * 12, 2);
      }
      break;
    case G::Candles:
      for (int16_t x : {static_cast<int16_t>(cx - 5), static_cast<int16_t>(cx + 5)}) {
        canvas.fillRect(x - 3, cy - 2, 6, 13, 0);
        drawFlame(x, cy - 4, 9);
      }
      canvas.fillRect(cx - 11, cy + 11, 22, 2, 0);
      break;
    case G::Cup:
      canvas.fillTriangle(cx - 9, cy - 11, cx + 9, cy - 11, cx, cy + 1, 0);
      canvas.fillRect(cx - 9, cy - 11, 19, 3, 0);
      canvas.fillRect(cx - 1, cy, 3, 9, 0);
      canvas.fillRoundRect(cx - 7, cy + 9, 15, 3, 1, 0);
      canvas.drawLine(cx - 6, cy - 7, cx + 6, cy - 7, 1);
      break;
    case G::Stars:
      drawSparkle(cx - 4, cy + 1, 9);
      drawSparkle(cx + 8, cy - 8, 5);
      drawSparkle(cx + 8, cy + 9, 4);
      break;
    case G::Book: drawOpenBook(cx, cy); break;
    case G::Challah:
      canvas.fillRoundRect(cx - 13, cy - 5, 27, 13, 6, 0);
      canvas.fillCircle(cx, cy - 6, 5, 0);
      for (int16_t x = -7; x <= 7; x += 7) thickLine(cx + x - 2, cy - 4, cx + x + 3, cy + 7, 2, 1);
      canvas.fillRect(cx - 13, cy + 10, 27, 2, 0);
      break;
    case G::Havdalah:
      canvas.fillRect(cx - 4, cy - 3, 8, 15, 0);
      for (int16_t y = cy - 1; y < cy + 12; y += 4) canvas.drawLine(cx - 4, y + 3, cx + 3, y, 1);
      drawFlame(cx, cy - 5, 9);
      drawSparkle(cx + 9, cy - 9, 4);
      drawSparkle(cx - 9, cy - 4, 3);
      break;
    case G::Coffee:
      canvas.fillRoundRect(cx - 10, cy - 3, 15, 13, 3, 0);
      canvas.drawCircle(cx + 6, cy + 2, 4, 0);
      canvas.drawCircle(cx + 6, cy + 2, 3, 0);
      canvas.fillRect(cx - 12, cy + 11, 21, 2, 0);
      for (int16_t x : {static_cast<int16_t>(cx - 6), static_cast<int16_t>(cx)}) {
        thickLine(x, cy - 6, x + 2, cy - 9, 1.5f);
        thickLine(x + 2, cy - 9, x, cy - 12, 1.5f);
      }
      break;
    case G::Lamp:
      canvas.fillTriangle(cx - 10, cy - 1, cx + 10, cy - 1, cx - 5, cy - 11, 0);
      canvas.fillTriangle(cx + 10, cy - 1, cx - 5, cy - 11, cx + 5, cy - 11, 0);
      canvas.fillRect(cx - 1, cy - 1, 3, 11, 0);
      canvas.fillRoundRect(cx - 7, cy + 10, 15, 3, 1, 0);
      drawSparkle(cx + 11, cy - 11, 3);
      break;
    case G::Twilight:
      canvas.fillCircle(cx, cy, 11, 0);
      canvas.fillCircle(cx, cy, 8, 1);
      canvas.fillRect(cx, cy - 8, 9, 17, 0);
      canvas.fillCircle(cx, cy, 8, 0);
      canvas.fillRect(cx - 8, cy - 8, 8, 17, 1);
      break;
    case G::None: break;
  }
}

// The weekend part of the day at the observation time, using that day's sunset,
// else the nearest forecast day's, else a typical sunset for the month.
static Weekend::Phase weekendPhase(const WeatherReport &weather) {
  const int64_t now = DataParse::minuteOf(weather.observedAt.substring(0, 16).c_str());
  if (now < 0) return Weekend::Phase::None;
  const int minute = now % Timeline::MINUTES_PER_DAY;
  const Timeline::SunDay *sun = Timeline::sunDayAt(weather.sun, FORECAST_DAYS, now);
  for (uint8_t i = 0; !sun && i < FORECAST_DAYS; i++)
    if (weather.sun[i].available()) sun = &weather.sun[i];
  const int sunset = sun ? sun->set % Timeline::MINUTES_PER_DAY :
      Weekend::typicalSunset(weather.observedAt.substring(5, 7).toInt());
  return Weekend::phase(DataParse::weekday(weather.observedAt.c_str()), minute, sunset);
}

// Today's calendar events (or the Hebrew date if none), centred between the title
// and the date with the moon phase disc just before them. Up to two events
// are shown, separated by a dot; if they do not fit, only the first, then its
// English title in a smaller font, then none. On Friday and Saturday a weekend
// glyph precedes the text, and a built-in notable date follows it, each only if
// it still fits (the glyph is kept before the note). Without room for the moon,
// nothing is drawn.
static void drawHeaderStatus(const WeatherReport &weather, const Calendar::Events *events,
                             int16_t left, int16_t right) {
  constexpr int16_t radius = 13, mid = 28, margin = 24, dotGap = 14;
  constexpr int16_t glyphGap = 10, dotWidth = 2 * dotGap + 4, moonGap = 14;
  if (!weather.available || right - left < 2 * margin + 2 * radius) return;
  const int64_t local = DataParse::minuteOf(weather.observedAt.substring(0, 16).c_str());
  const Moon::Phase phase = local >= 0 ? Moon::at(local - utcOffset(weather, local)) :
                                         Moon::Phase{};
  const int16_t areaLeft = left + margin, area = right - margin - areaLeft;
  const int16_t moonWidth = phase.valid ? 2 * radius + moonGap : 0;
  Calendar::Event today[2];
  char date[Calendar::DATE];
  weather.observedAt.substring(0, 10).toCharArray(date, sizeof(date));
  const uint8_t count = events ? Calendar::eventsOn(*events, date, today, 2) : 0;
  const int16_t room = area - moonWidth;
  String texts[2];
  const GFXfont *fonts[2];
  int16_t widths[2];
  uint8_t shown = 0;
  int16_t width = 0;
  if (!count) {
    const char *hebrewDate = events ? Calendar::hebrewDateOn(*events, date) : nullptr;
    if (hebrewDate && textWidth(hebrewDate, &HebrewSans) <= room) {
      texts[0] = hebrewDate;
      fonts[0] = &HebrewSans;
      shown = 1;
      width = textWidth(texts[0], fonts[0]);
    }
  } else {
    for (uint8_t i = 0; i < count; i++) {
      eventText(today[i], texts[i], fonts[i]);
      widths[i] = textWidth(texts[i], fonts[i]);
    }
    if (count == 2 && widths[0] + dotWidth + widths[1] <= room) {
      shown = 2;
      width = widths[0] + dotWidth + widths[1];
    } else if (widths[0] <= room) {
      shown = 1;
      width = widths[0];
    } else if (textWidth(today[0].title, &FreeSans9pt7b) <= room) {
      texts[0] = today[0].title;
      fonts[0] = &FreeSans9pt7b;
      shown = 1;
      width = textWidth(texts[0], fonts[0]);
    }
  }
  const WeekendGlyph glyph = weekendGlyph(weekendPhase(weather));
  const int16_t glyphWidth = WEEKEND_GLYPH + (shown ? glyphGap : 0);
  const bool withGlyph = glyph != WeekendGlyph::None && width + glyphWidth <= room;
  if (withGlyph) width += glyphWidth;
  const char *note = Calendar::notableDate(date);
  const GFXfont *noteFont = nullptr;
  int16_t noteWidth = 0;
  if (note) {
    const int16_t separator = shown ? dotWidth : withGlyph ? glyphGap : 0;
    for (const GFXfont *font : {&FreeSans12pt7b, &FreeSans9pt7b}) {
      noteWidth = separator + textWidth(note, font);
      if (width + noteWidth <= room) {
        noteFont = font;
        break;
      }
    }
    if (noteFont) width += noteWidth;
  }
  // The moon and the text are centred together; the gap only separates the two.
  const int16_t total = (phase.valid ? 2 * radius : 0) + (phase.valid && width ? moonGap : 0) + width;
  if (!total) return;
  int16_t x = areaLeft + (area - total) / 2;
  if (phase.valid) {
    drawMoonDisc(x + radius, mid, radius, phase);
    x += 2 * radius + moonGap;
  }
  if (!width) return;
  if (withGlyph) {
    drawWeekendGlyph(glyph, x + WEEKEND_GLYPH / 2, mid);
    x += WEEKEND_GLYPH + glyphGap;
  }
  if (shown) {
    x = drawText(texts[0], x, 36, fonts[0]);
    if (shown == 2) {
      canvas.fillCircle(x + dotGap + 2, mid + 2, 2, 0);
      x = drawText(texts[1], x + dotWidth, 36, fonts[1]);
    }
  }
  if (noteFont) {
    if (shown) {
      canvas.fillCircle(x + dotGap + 2, mid + 2, 2, 0);
      x += dotWidth;
    }
    drawText(note, x, 36, noteFont);
  }
}

// Battery charge as a battery outline on the header rule, under the date and
// time. Low: it grows and states the charge left. Critical: it turns black and
// asks for a charge.
static int16_t drawBatteryShell(int16_t left, int16_t top, int16_t right, int16_t height,
                                bool solid) {
  const int16_t nubWidth = height > 10 ? 4 : 3, nubHeight = height > 10 ? 9 : 6;
  const int16_t bodyRight = right - nubWidth;
  canvas.fillRect(left - 6, top, right - left + 6, height, 1);
  const int16_t radius = height > 10 ? 4 : 2;
  if (solid) canvas.fillRoundRect(left, top, bodyRight - left, height, radius, 0);
  else canvas.drawRoundRect(left, top, bodyRight - left, height, radius, 0);
  if (!solid && height > 10)
    canvas.drawRoundRect(left + 1, top + 1, bodyRight - left - 2, height - 2, radius - 1, 0);
  canvas.fillRect(bodyRight, top + (height - nubHeight) / 2, nubWidth, nubHeight, 0);
  return bodyRight;
}

static void drawBatteryGauge(const Battery::Reading &battery, int16_t left, int16_t right) {
  const Battery::Level level = Battery::level(battery);
  if (level == Battery::Level::Critical) {
    constexpr int16_t top = 42, height = 19;
    const int16_t body = drawBatteryShell(left, top, right, height, true);
    drawText("Charge battery  " + String(battery.percent) + "%", (left + body) / 2,
             top + 15, &FreeSansBold9pt7b, Align::Center, 1, 1);
    return;
  }
  if (level == Battery::Level::Low) {
    constexpr int16_t top = 42, height = 19;
    const int16_t body = drawBatteryShell(left, top, right, height, false);
    const int16_t fill = Battery::fillWidth(body - left - 8, battery.percent, 6);
    canvas.fillRect(left + 4, top + 4, fill, height - 8, 0);
    drawText(String(battery.percent) + "% left", body - 8, top + 15, &FreeSansBold9pt7b,
             Align::Right);
    return;
  }
  constexpr int16_t top = 46, height = 10;
  const int16_t body = drawBatteryShell(left, top, right, height, false);
  const int16_t fill = Battery::fillWidth(body - left - 4, battery.percent);
  if (fill > 0) canvas.fillRect(left + 2, top + 2, fill, height - 4, 0);
}

static void drawChargingBolt(int16_t right, int16_t mid) {
  const int16_t x = right - 12;
  canvas.fillTriangle(x + 8, mid - 11, x, mid + 2, x + 6, mid + 2, 0);
  canvas.fillTriangle(x + 5, mid - 2, x + 11, mid - 2, x + 3, mid + 11, 0);
}

static void drawHeader(const WeatherReport &weather, const char *title,
                       const Battery::Reading &battery, const FetchStatus &fetch,
                       const Calendar::Events *events = nullptr, bool showStatus = false) {
  const int16_t titleEnd = drawText(title, 28, 36, &FreeSansBold12pt7b);
  int16_t dateStart = W - 28, dateEnd = W - 28;
  // A failed refresh names its cause and the next retry; the date keeps the
  // time of the last successful weather fetch.
  if (fetch.status != Schedule::Status::Ok)
    dateStart = dateEnd = drawFetchStatus(fetch, weather, W - 28, 36) - 16;
  if (weather.available) {
    const String updated = weather.fetchedAt.length() >= 16 ?
        longDate(weather.fetchedAt) + "   " + weather.fetchedAt.substring(11, 16) :
        String("Fetch time unknown");
    const int16_t right = W - 28;
    if (fetch.status != Schedule::Status::Ok) {
    } else if (weather.stale) {
      drawStaleBadge(right, 36);
      dateEnd = right - textWidth("OFFLINE - LAST DATA", &FreeSansBold9pt7b) - 40;
    }
    drawText(updated, dateEnd, 36, &FreeSans12pt7b, Align::Right);
    dateStart = dateEnd - textWidth(updated, &FreeSans12pt7b);
  }
  // Without a date the gauge keeps a fixed width at the right of the rule.
  const int16_t gaugeLeft = dateEnd - dateStart >= 120 ? dateStart : dateEnd - 180;
  if (Battery::known(battery)) {
    dateStart = min(dateStart, gaugeLeft);
    // Only a charging bolt takes title-row space; low warnings live in the gauge.
    if (battery.charging) {
      drawChargingBolt(dateStart - 14, 28);
      dateStart -= 14 + 12;
    }
  }
  if (showStatus) drawHeaderStatus(weather, events, titleEnd, dateStart);
  canvas.fillRect(28, 50, W - 56, 2, 0);
  if (Battery::known(battery)) drawBatteryGauge(battery, gaugeLeft, dateEnd);
}

// Hero: condition icon, temperature, description, a 3-hour trend and today's range.
static constexpr int16_t HERO_RIGHT = 398;

// A star of David outline: two interlaced triangles drawn twice for weight.
static void drawStarOfDavid(Adafruit_GFX &g, int16_t cx, int16_t cy, int16_t r, uint16_t ink) {
  for (int16_t t = 0; t < 2; t++) {
    const float s = r - t;
    g.drawTriangle(cx, cy - s, cx - s * 0.866f, cy + s / 2, cx + s * 0.866f, cy + s / 2, ink);
    g.drawTriangle(cx, cy + s, cx - s * 0.866f, cy - s / 2, cx + s * 0.866f, cy - s / 2, ink);
  }
}

// Calendar event icon in a square of EVENT_ICON_SIZE pixels at (x, y) on `g`. The flags
// and the matzah have no suitable monochrome emoji and are drawn here.
static void drawEventIcon(Adafruit_GFX &g, Calendar::Icon icon, int16_t x, int16_t y,
                          uint16_t ink = 0) {
  const uint16_t paper = !ink;
  constexpr int16_t s = EVENT_ICON_SIZE;
  const uint8_t index = static_cast<uint8_t>(icon);
  if (index < sizeof(EVENT_ICONS) / sizeof(EVENT_ICONS[0]) && EVENT_ICONS[index]) {
    g.drawBitmap(x, y, EVENT_ICONS[index], s, s, ink);
    return;
  }
  if (icon == Calendar::Icon::Matzah) {
    // A square cracker: outline, rows of perforations and a few baked spots.
    const int16_t m = 3, side = s - 2 * m;
    for (int16_t t = 0; t < 3; t++)
      g.drawRoundRect(x + m + t, y + m + t, side - 2 * t, side - 2 * t, 6 - t, ink);
    for (int16_t row = y + m + 10; row < y + m + side - 6; row += 9)
      for (int16_t px = x + m + 7; px < x + m + side - 7; px += 5) g.fillRect(px, row, 3, 3, ink);
    const int8_t spots[][3] = {{15, 15, 4}, {40, 21, 3}, {26, 35, 4}, {44, 45, 4}, {13, 46, 3}};
    for (const auto &spot : spots) g.fillCircle(x + spot[0], y + spot[1], spot[2], ink);
    return;
  }
  const int16_t h = s * 7 / 10, top = y + (s - h) / 2;
  if (icon == Calendar::Icon::IsraelFlag) {
    g.drawRoundRect(x, top, s, h, 3, ink);
    g.drawRoundRect(x + 1, top + 1, s - 2, h - 2, 2, ink);
    const int16_t stripe = h / 7;
    g.fillRect(x + 1, top + stripe, s - 2, stripe, ink);
    g.fillRect(x + 1, top + h - 2 * stripe, s - 2, stripe, ink);
    drawStarOfDavid(g, x + s / 2, top + h / 2, h / 5, ink);
  } else if (icon == Calendar::Icon::UsFlag) {
    const int16_t stripe = h / 13;
    const int16_t height = stripe * 13;
    for (int16_t i = 0; i < 13; i += 2) g.fillRect(x, top + i * stripe, s, stripe, ink);
    g.drawRect(x, top, s, height, ink);
    const int16_t cantonW = s * 2 / 5, cantonH = stripe * 7;
    g.fillRect(x, top, cantonW, cantonH, ink);
    for (int16_t row = 0; row < 4; row++)
      for (int16_t col = 0; col < 5; col++)
        g.fillRect(x + 3 + col * (cantonW - 6) / 4 - 1 + (row % 2) * 2,
                   top + 3 + row * (cantonH - 6) / 3 - 1, 2, 2, paper);
  }
}

// An event icon reduced to `size` pixels: drawn full size off-screen, then each
// target pixel is inked when at least a third of its source area is. An icon
// on a filled tile (its outer ring mostly ink) is inverted inside a thin frame
// so it does not read as a dark block at this size.
static void drawSmallEventIcon(Calendar::Icon icon, int16_t x, int16_t y, int16_t size) {
  constexpr int16_t s = EVENT_ICON_SIZE, ring = 4;
  static GFXcanvas1 full(s, s);
  if (!full.getBuffer() || size <= 0 || size > s) return;
  full.fillScreen(0);
  drawEventIcon(full, icon, 0, 0, 1);
  int32_t edge = 0, edgeArea = 0;
  for (int16_t sy = 0; sy < s; sy++)
    for (int16_t sx = 0; sx < s; sx++)
      if (sx < ring || sy < ring || sx >= s - ring || sy >= s - ring) {
        edge += full.getPixel(sx, sy);
        edgeArea++;
      }
  const bool invert = 2 * edge > edgeArea;
  for (int16_t ty = 0; ty < size; ty++) {
    const int16_t y0 = ty * s / size, y1 = (ty + 1) * s / size;
    for (int16_t tx = 0; tx < size; tx++) {
      const int16_t x0 = tx * s / size, x1 = (tx + 1) * s / size;
      int16_t inked = 0;
      for (int16_t sy = y0; sy < y1; sy++)
        for (int16_t sx = x0; sx < x1; sx++) inked += full.getPixel(sx, sy);
      const int16_t area = (x1 - x0) * (y1 - y0);
      if (invert ? 3 * (area - inked) >= area : 3 * inked >= area)
        canvas.drawPixel(x + tx, y + ty, 0);
    }
  }
  if (invert) canvas.drawRoundRect(x, y, size, size, 3, 0);
}

// The day's main calendar event icon in the gap between the temperature and the
// outside panel, if there is room.
static void drawHeroEvent(const Dashboard &data, int16_t temperatureEnd, int16_t right) {
  constexpr int16_t s = EVENT_ICON_SIZE;
  if (right - s < temperatureEnd + 14 || data.weather.observedAt.length() < 10) return;
  char date[Calendar::DATE];
  data.weather.observedAt.substring(0, 10).toCharArray(date, sizeof(date));
  Calendar::Event event;
  if (!Calendar::eventsOn(data.events, date, &event, 1) || event.icon == Calendar::Icon::None)
    return;
  drawEventIcon(canvas, event.icon, right - s, 90);
}

static void drawTrendTriangle(int16_t x, int16_t mid, bool rising) {
  if (rising) canvas.fillTriangle(x, mid + 5, x + 12, mid + 5, x + 6, mid - 6, 0);
  else canvas.fillTriangle(x, mid - 5, x + 12, mid - 5, x + 6, mid + 6, 0);
}

static void drawCurrent(const Dashboard &data, bool narrow = false) {
  const WeatherReport &weather = data.weather;
  if (!weather.available) {
    drawText("Weather", 28, 105, &FreeSansBold18pt7b);
    drawText("unavailable", 28, 145, &FreeSansBold18pt7b);
    return;
  }
  drawWeatherIcon(weather.weatherCode, weather.isDay, narrow ? 24 : 16,
                  narrow ? 81 : 58, narrow ? 106 : 128);
  const int16_t left = narrow ? 141 : 150, right = narrow ? 308 : HERO_RIGHT;
  const int16_t temperatureY = narrow ? 180 : 171;
  const int16_t descriptionY = narrow ? 224 : 214, rangeY = narrow ? 256 : 242;
  constexpr int16_t ring = 10, fallbackRing = 9;
  const String digits = String(static_cast<long>(lroundf(weather.temperatureC)));
  int16_t temperatureEnd;
  if (left + textWidth(digits, &LargeDigits) + degreeGap(ring) + 2 * ring <= right) {
    temperatureEnd =
        drawTemperature(weather.temperatureC, left, temperatureY, &LargeDigits, Align::Left, 1, ring);
  } else {
    const auto *font = &FreeSansBold24pt7b;
    const uint8_t size = left + textWidth(digits, font, 2) +
                         degreeGap(fallbackRing) + 2 * fallbackRing <= right ? 2 : 1;
    temperatureEnd =
        drawTemperature(weather.temperatureC, left, temperatureY, font, Align::Left, size, fallbackRing);
  }
  drawHeroEvent(data, temperatureEnd, right);

  const String description = WeatherCodes::description(weather.weatherCode);
  const GFXfont *descriptionFont = &FreeSansBold18pt7b;
  for (const auto *font : {&FreeSansBold12pt7b, &FreeSansBold9pt7b}) {
    if (textWidth(description, descriptionFont) <= right - 28) break;
    descriptionFont = font;
  }
  const int16_t descriptionEnd = drawText(description, 28, descriptionY, descriptionFont);
  const HourlyReport &hourly = data.hourly;
  constexpr uint8_t trendHour = 3;
  if (!weather.stale && hourly.available && !hourly.stale && hourly.count > trendHour &&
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

  const GFXfont *labelFont = narrow ? &FreeSans9pt7b : &FreeSans12pt7b;
  const GFXfont *valueFont = narrow ? &FreeSansBold9pt7b : &FreeSansBold12pt7b;
  int16_t x = drawText("Feels ", 28, rangeY, labelFont);
  x = drawTemperature(weather.feelsLikeC, x, rangeY, valueFont, Align::Left, 1, 3);
  x = drawText("    High ", x, rangeY, labelFont);
  x = drawTemperature(weather.highC, x, rangeY, valueFont, Align::Left, 1, 3);
  x = drawText("    Low ", x, rangeY, labelFont);
  drawTemperature(weather.lowC, x, rangeY, valueFont, Align::Left, 1, 3);
  for (int16_t gx = 28; gx <= right; gx += 4) canvas.drawPixel(gx, narrow ? 278 : 254, 0);
}

enum class SolarEvent : uint8_t { Dawn, Sunrise, Sunset };

static const char *solarEventText(SolarEvent event) {
  if (event == SolarEvent::Dawn) return "Dawn";
  return event == SolarEvent::Sunrise ? "Sunrise" : "Sunset";
}

static void drawSolarEvent(SolarEvent event, int16_t x, int16_t y) {
  canvas.fillCircle(x + 10, y + 8, 5, 0);
  canvas.fillRect(x + 4, y + 8, 13, 6, 1);
  canvas.fillRect(x + 1, y + 8, 19, 2, 0);
  if (event == SolarEvent::Dawn) {
    canvas.drawFastVLine(x + 10, y, 2, 0);
    canvas.drawLine(x + 2, y + 3, x + 4, y + 5, 0);
    canvas.drawLine(x + 18, y + 3, x + 16, y + 5, 0);
  } else {
    const int16_t tip = y + (event == SolarEvent::Sunrise ? 12 : 19);
    const int16_t wing = tip + (event == SolarEvent::Sunrise ? 4 : -4);
    canvas.drawFastVLine(x + 10, y + 12, 8, 0);
    canvas.drawLine(x + 6, wing, x + 10, tip, 0);
    canvas.drawLine(x + 14, wing, x + 10, tip, 0);
  }
}

struct DaylightWindow {
  int64_t start, end;
  int16_t left, right;
  const Timeline::SunDay *first, *last;

  int16_t pointX(int64_t minute) const {
    return left + static_cast<int16_t>(((minute - start) * (right - left) + (end - start) / 2) /
                                       (end - start));
  }

  int64_t minuteAt(int16_t x) const {
    const int16_t span = right - left;
    return start + ((x - left) * (end - start) + span / 2) / span;
  }

  const Timeline::SunDay *dayAt(int64_t minute) const {
    return minute / Timeline::MINUTES_PER_DAY == start / Timeline::MINUTES_PER_DAY ? first : last;
  }

  int utcOffset() const {
    return Timeline::utcOffsetMinutes(first ? *first : *last, LOCATION_LONGITUDE);
  }
};

static constexpr int16_t DAYLIGHT_LABEL_OFFSET = 25;

static void drawDaylightLabels(const DaylightWindow &light, int16_t bottom) {
  const int16_t labelY = bottom + DAYLIGHT_LABEL_OFFSET, iconY = labelY - 8;
  constexpr int16_t iconSize = 20, timeGap = 6, labelGap = 11;
  constexpr int16_t firstLabel = 28, lastLabel = W - 28;
  const GFXfont *nameFont = &FreeSans12pt7b;
  if (!light.first && !light.last) {
    drawText("Daylight times unavailable", W / 2, labelY, &FreeSans12pt7b, Align::Center);
    return;
  }

  struct Label {
    String name;
    String times;
    SolarEvent event;
    int16_t tick, secondTick, left, width, timeOffset;
  };
  // A 24-sample local timeline covers at most two dates.
  Label labels[6];
  uint8_t count = 0;
  const Timeline::SunDay *days[] = {light.first, light.last == light.first ? nullptr : light.last};
  for (const Timeline::SunDay *day : days) {
    if (!day) continue;
    const int64_t times[] = {day->dawn(), day->rise, day->set};
    auto visible = [&](int64_t minute) { return minute >= light.start && minute <= light.end; };
    auto clockText = [](int64_t minute) {
      const int localMinute = minute % Timeline::MINUTES_PER_DAY;
      char clock[6];
      snprintf(clock, sizeof(clock), "%02d:%02d", localMinute / 60, localMinute % 60);
      return String(clock);
    };
    for (uint8_t i = 0; i < 3; i++) {
      const int64_t minute = times[i];
      if (!visible(minute)) continue;
      const auto event = static_cast<SolarEvent>(i);
      if (event == SolarEvent::Dawn && visible(day->rise)) {
        labels[count++] = {"Morning", clockText(minute) + ", " + clockText(day->rise),
                           event, light.pointX(minute), light.pointX(day->rise), 0, 0, 0};
        ++i;
      } else if (event == SolarEvent::Sunset) {
        labels[count++] = {solarEventText(event), clockText(minute), event,
                           light.pointX(minute), -1, 0, 0, 0};
      } else {
        // A standalone dawn or sunrise keeps the original regular label.
        labels[count++] = {String(solarEventText(event)) + " " + clockText(minute), "", event,
                           light.pointX(minute), -1, 0, 0, 0};
      }
    }
  }
  const GFXfont *timeFont = &FreeSansBold12pt7b;
  for (const GFXfont *candidate : {&FreeSansBold12pt7b, &FreeSans9pt7b}) {
    int16_t total = 0, minX = firstLabel;
    timeFont = candidate;
    for (uint8_t i = 0; i < count; i++) {
      Label &label = labels[i];
      label.timeOffset = iconSize + 5 + textWidth(label.name, nameFont);
      label.width = label.timeOffset;
      if (label.times.length()) {
        label.timeOffset += timeGap;
        label.width = label.timeOffset + textWidth(label.times, timeFont);
      }
      int16_t x = label.tick - label.width / 2;
      if (label.secondTick >= 0) x = (label.tick + label.secondTick - label.width) / 2;
      else if (label.event == SolarEvent::Dawn) x = label.tick - label.width - labelGap / 2;
      else if (label.event == SolarEvent::Sunrise) x = label.tick + labelGap / 2;
      label.left = max(x, minX);
      minX = label.left + label.width + labelGap;
      total += label.width + labelGap;
    }
    if (total - labelGap <= lastLabel - firstLabel) break;
  }
  int16_t limit = lastLabel;
  for (int i = count - 1; i >= 0; i--) {
    Label &label = labels[i];
    label.left = min<int16_t>(label.left, limit - label.width);
    limit = label.left - labelGap;
  }
  for (uint8_t i = 0; i < count; i++) {
    const Label &label = labels[i];
    const int16_t y = bottom + 4;
    canvas.drawFastVLine(label.tick, bottom + 1, y - bottom, 0);
    const int16_t endTick = label.secondTick >= 0 ? label.secondTick : label.tick;
    if (endTick != label.tick) canvas.drawFastVLine(endTick, bottom + 1, y - bottom, 0);
    const int16_t leader = constrain((label.tick + endTick) / 2, label.left,
                                     label.left + label.width - 1);
    canvas.drawLine(min(label.tick, leader), y, max(endTick, leader), y, 0);
    drawSolarEvent(label.event, label.left, iconY - iconSize / 2);
    drawText(label.name, label.left + iconSize + 5, labelY, nameFont);
    if (label.times.length())
      drawText(label.times, label.left + label.timeOffset, labelY, timeFont);
  }

  // Daytime shows the sun; at night the moon's phase disc appears only where
  // the moon is above the horizon.
  const int offset = light.utcOffset();
  auto drawPhase = [&](int64_t begin, int64_t finish, bool day) {
    const int64_t a = max(begin, light.start), b = min(finish, light.end);
    if (a >= b) return;
    constexpr int16_t size = 22;
    const int16_t startX = light.pointX(a), endX = light.pointX(b);
    const int16_t center = (startX + endX) / 2;
    constexpr int16_t padding = size / 2 + 5;
    for (int16_t distance = 0; distance <= (endX - startX) / 2 - padding; distance++) {
      for (int x : {center - distance, center + distance}) {
        bool clear = true;
        for (uint8_t i = 0; i < count && clear; i++)
          clear = x + padding <= labels[i].left ||
                  x - padding >= labels[i].left + labels[i].width;
        if (!clear) continue;
        if (day) {
          drawWeatherIcon(WeatherCodes::Family::Clear, day, x - size / 2, iconY - size / 2, size);
          return;
        }
        const int64_t minute = light.minuteAt(x);
        if (Moon::horizonAltitude(minute - offset, LOCATION_LATITUDE, LOCATION_LONGITUDE) <= 0)
          continue;
        drawMoonDisc(x, iconY, size / 2 - 2, Moon::at(minute - offset));
        return;
      }
    }
  };
  for (const Timeline::SunDay *day : days) {
    if (!day) continue;
    const int64_t midnight = day->rise - day->rise % Timeline::MINUTES_PER_DAY;
    const int64_t nightStart = day == light.last && day != light.first && light.first ?
        light.first->set + light.first->twilight : midnight;
    drawPhase(nightStart, day->rise - day->twilight, false);
    drawPhase(day->rise, day->set, true);
    if (day == light.last || !light.last)
      drawPhase(day->set + day->twilight, midnight + Timeline::MINUTES_PER_DAY, false);
  }
}

static void drawMiniIcon(int kind, int16_t x, int16_t y, int16_t size);

// Arrow centred on (x, y) about 11 px across: up, down or right (steady).
static void drawTendencyArrow(Pressure::Tendency tendency, int16_t x, int16_t y) {
  using Pressure::Tendency;
  if (tendency == Tendency::Rising) {
    canvas.fillTriangle(x, y - 6, x - 5, y - 1, x + 5, y - 1, 0);
    canvas.fillRect(x - 1, y - 1, 3, 7, 0);
  } else if (tendency == Tendency::Falling) {
    canvas.fillTriangle(x, y + 6, x - 5, y + 1, x + 5, y + 1, 0);
    canvas.fillRect(x - 1, y - 6, 3, 7, 0);
  } else if (tendency == Tendency::Steady) {
    canvas.fillTriangle(x + 6, y, x + 1, y - 5, x + 1, y + 5, 0);
    canvas.fillRect(x - 6, y - 1, 7, 3, 0);
  }
}

static void drawHazard(Timeline::Hazard hazard, int16_t x, int16_t y) {
  using Timeline::Hazard;
  switch (hazard) {
    case Hazard::Storm:
      canvas.fillTriangle(x + 2, y - 9, x - 7, y + 2, x + 2, y + 2, 0);
      canvas.fillTriangle(x - 2, y - 2, x + 7, y - 2, x - 3, y + 9, 0);
      break;
    case Hazard::Ice:
    case Hazard::HeavyRain:
      for (int16_t dx : {-6, 0, 6}) {
        const int16_t dy = dx == 0 ? -3 : 0;
        thickLine(x + dx + 2, y - 4 + dy, x + dx - 2, y + (hazard == Hazard::Ice ? 1 : 6) + dy, 3);
      }
      if (hazard == Hazard::Ice) canvas.fillRect(x - 8, y + 6, 17, 2, 0);
      break;
    case Hazard::Snow:
      thickLine(x, y - 8, x, y + 8, 2);
      thickLine(x - 7, y - 4, x + 7, y + 4, 2);
      thickLine(x - 7, y + 4, x + 7, y - 4, 2);
      break;
    case Hazard::Dust:
      for (int16_t dy : {-5, 0, 5}) {
        canvas.fillRect(x - 8, y + dy, 2, 2, 0);
        canvas.fillRect(x - 3 + (dy == 0 ? 3 : 0), y + dy, 9, 2, 0);
      }
      break;
    case Hazard::Gust:
      drawMiniIcon(2, x - 8, y - 8, 16);
      break;
    case Hazard::None:
      break;
  }
}

// Full-width chart: temperature curve, hourly rain bars and a shared light rail.
// Hazard lanes start at `laneStart`; the plot starts at `chartTop` or below the lanes.
static void drawTimeline(const Dashboard &data, int16_t chartTop, int16_t laneStart,
                         int16_t bottom) {
  const HourlyReport &hourly = data.hourly;
  if (!hourly.available || hourly.count == 0) {
    drawText("Hourly forecast unavailable", 28, 445, &FreeSans12pt7b);
    return;
  }

  const int16_t left = 75, right = W - 37;
  const float step = static_cast<float>(right - left) / (FORECAST_HOURS - 1);
  auto pointX = [&](float index) { return left + index * step; };
  int64_t minutes[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++)
    minutes[i] = DataParse::minuteOf(hourly.hours[i].time.c_str());
  const bool connected = Timeline::consecutive(minutes, hourly.count);

  int16_t lane = laneStart;
  if (connected) {
    // All hazards share one lane. Each kind has its own gray; where a
    // precipitation window overlaps a wind/dust window, the bar splits into
    // precipitation (upper half) and air (lower half).
    struct Window {
      Timeline::Hazard hazard;
      int16_t a, b;
      bool air;
    };
    Window windows[2 * FORECAST_HOURS];
    uint8_t windowCount = 0;
    for (bool precipitation : {true, false}) {
      Timeline::hazardWindows(hourly.count, [&](uint8_t end) {
        const HourForecast &hour = hourly.hours[end];
        return precipitation ? Timeline::precipitationHazard(hour.hasCode ? hour.code : NAN) :
            Timeline::airHazard(hour.gust, hourly.hours[end - 1].dust, hour.dust);
      }, [&](Timeline::Hazard hazard, uint8_t first, uint8_t last) {
        if (windowCount < 2 * FORECAST_HOURS)
          windows[windowCount++] = {hazard, static_cast<int16_t>(lroundf(pointX(first))),
                                    static_cast<int16_t>(lroundf(pointX(last))), !precipitation};
      });
    }
    if (windowCount) {
      using Timeline::Hazard;
      // Each kind draws the lane's timeline line with its own texture.
      auto ink = [](Hazard hazard, int16_t x, int16_t dy) {
        switch (hazard) {
          case Hazard::Storm: return true;                                // solid
          case Hazard::HeavyRain: return x % 9 < 6;                       // long dashes
          case Hazard::Ice: return x % 12 < 6 || x % 12 == 8;             // dash and dot
          case Hazard::Snow: return x % 4 < 2;                            // dots
          case Hazard::Gust: return ((x + dy) & 1) == 0;                  // 50% gray
          case Hazard::Dust: return (x + dy) % 4 == 0;                    // diagonal hatch
          case Hazard::None: break;
        }
        return false;
      };
      auto at = [&](int16_t x, bool air) -> const Window * {
        for (uint8_t i = 0; i < windowCount; i++)
          if (windows[i].air == air && x >= windows[i].a && x <= windows[i].b) return &windows[i];
        return nullptr;
      };
      for (int16_t x = left; x <= right; x++) {
        const Window *wet = at(x, false), *air = at(x, true);
        if (!wet && !air) continue;
        for (int16_t dy = -3; dy <= 3; dy++) {
          // One 5 px line, or two 3 px lines with a 1 px gap where windows overlap.
          const Window *w = wet && air ? (dy < 0 ? wet : dy > 0 ? air : nullptr) :
              abs(dy) <= 2 ? (wet ? wet : air) : nullptr;
          if (w && ink(w->hazard, x, dy)) canvas.drawPixel(x, lane + dy, 0);
        }
      }
      for (uint8_t i = 0; i < windowCount; i++) {  // end ticks
        canvas.drawFastVLine(windows[i].a, lane - 5, 11, 0);
        canvas.drawFastVLine(windows[i].b, lane - 5, 11, 0);
      }
      // Icons on white tiles at window centres, nudged sideways to avoid each other.
      int16_t placed[2 * FORECAST_HOURS];
      uint8_t placedCount = 0;
      for (uint8_t i = 0; i < windowCount; i++) {
        const Window &w = windows[i];
        const int16_t centre = (w.a + w.b) / 2;
        auto free = [&](int16_t x) {
          for (uint8_t j = 0; j < placedCount; j++)
            if (abs(placed[j] - x) < 24) return false;
          return x - 11 >= left - 6 && x + 11 <= right + 6;
        };
        int16_t x = centre;
        for (int16_t d = 0; d <= 120 && !free(x); d++)
          x = free(centre + d) ? centre + d : centre - d;
        if (!free(x)) continue;
        placed[placedCount++] = x;
        canvas.fillRoundRect(x - 11, lane - 10, 23, 21, 4, 1);
        canvas.drawRoundRect(x - 11, lane - 10, 23, 21, 4, 0);
        drawHazard(w.hazard, x, lane);
      }
      lane += 19;
    }
  }
  const int16_t top = max<int16_t>(chartTop, lane - 5);
  const int64_t start = minutes[0], end = minutes[hourly.count - 1];
  const int16_t forecastRight = lroundf(pointX(hourly.count - 1));
  const DaylightWindow light{start, end, left, forecastRight,
      connected ? Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS, start) : nullptr,
      connected ? Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS, end) : nullptr};
  if (light.first || light.last) {
    for (int16_t x = light.left; x <= light.right; x++) {
      const int64_t minute = light.minuteAt(x);
      const auto *day = light.dayAt(minute);
      if (!day) continue;
      const uint8_t darkness = Timeline::darkness(*day, minute);
      if (!darkness) continue;
      for (int16_t y = top; y < bottom; y++)
        if (Timeline::shadePixel(darkness, x, y)) canvas.drawPixel(x, y, 0);
    }
  }
  float low = 1000, high = -1000;
  for (uint8_t i = 0; i < hourly.count; i++) {
    if (!hourly.hours[i].hasTemperature) continue;
    low = min(low, hourly.hours[i].temperature);
    high = max(high, hourly.hours[i].temperature);
  }
  const bool hasTemperatures = high >= low;
  if (hasTemperatures && high - low < 6) {
    const float mid = (high + low) / 2;
    low = mid - 3;
    high = mid + 3;
  }
  auto pointY = [&](float t) {
    return bottom - (t - low) * (bottom - top) / (high - low);
  };

  if (hasTemperatures) {
    const float minTick = 19 * (high - low) / (bottom - top);
    const int tick = minTick <= 5 ? 5 : minTick <= 10 ? 10 :
        static_cast<int>(ceilf(minTick / 10)) * 10;
    for (int t = static_cast<int>(ceilf(low / tick)) * tick; t <= high; t += tick) {
      const int16_t y = lroundf(pointY(t));
      const GFXfont *labelFont = textWidth(String(t), &FreeSans12pt7b) + 10 <= left - 31 ?
          &FreeSans12pt7b : &FreeSans9pt7b;
      drawTemperature(t, 28, y + 6, labelFont, Align::Left, 1, 3);
    }
  }
  canvas.drawFastHLine(left - 6, bottom, right - left + 12, 0);

  // Cloud cover rises from the axis as a lightly stippled profile with an outline,
  // capped at the lower 55% so it rarely meets the rain hanging from the top.
  const int16_t span = bottom - top;
  const int16_t cloudSpan = span * 55 / 100;
  bool hasCloud = false;
  int16_t previousCloudTop = -1;
  for (int16_t x = left; hourly.count >= 2 && x <= right; x++) {
    const float f = (x - left) / step;
    const uint8_t i = min<int>(hourly.count - 2, static_cast<int>(f));
    const float from = hourly.hours[i].cloud, to = hourly.hours[i + 1].cloud;
    if (!isfinite(from) || !isfinite(to)) {
      previousCloudTop = -1;
      continue;
    }
    hasCloud = true;
    const float cover = constrain(from + (to - from) * (f - i), 0.0f, 100.0f);
    const int16_t height = lroundf(cover * cloudSpan / 100);
    const int16_t cloudTop = bottom - height;
    if (height > 0) {
      for (int16_t y = cloudTop + 2; y < bottom; y++)
        if ((x % 4 == 0 && y % 4 == 0) || (x % 4 == 2 && y % 4 == 2)) canvas.drawPixel(x, y, 0);
      canvas.drawFastVLine(x, cloudTop, min<int16_t>(2, height), 0);
      if (previousCloudTop >= 0 && abs(previousCloudTop - cloudTop) > 1)
        canvas.drawFastVLine(x, min(previousCloudTop, cloudTop),
                             abs(previousCloudTop - cloudTop) + 1, 0);
    }
    previousCloudTop = cloudTop;
  }

  // Labels for the coming high and low, placed before the rain so whole drops
  // that would touch them are skipped instead of being clipped.
  struct TemperatureLabel {
    float t;
    int16_t left, baseline, width;
  };
  TemperatureLabel temperatureLabels[2];
  uint8_t temperatureLabelCount = 0;
  if (hasTemperatures) {
    int highIndex = -1, lowIndex = -1;
    for (uint8_t i = 1; i < hourly.count; i++) {
      const HourForecast &hour = hourly.hours[i];
      if (!hour.hasTemperature) continue;
      if (highIndex < 0 || hour.temperature > hourly.hours[highIndex].temperature) highIndex = i;
      if (lowIndex < 0 || hour.temperature < hourly.hours[lowIndex].temperature) lowIndex = i;
    }
    for (int index : {highIndex, lowIndex}) {
      if (index < 0 || (index == lowIndex && lowIndex == highIndex)) continue;
      const float t = hourly.hours[index].temperature;
      const bool above = index == highIndex;
      const int16_t x = lroundf(pointX(index)), y = lroundf(pointY(t));
      int16_t baseline = above ? y - 9 : y + 24;
      if (!above && baseline > bottom - 2) baseline = y - 9;
      if (above && baseline - 17 < top) baseline = y + 24;
      const int16_t width =
          textWidth(String(static_cast<long>(lroundf(t))), &FreeSansBold12pt7b) + degreeGap(3) + 6;
      temperatureLabels[temperatureLabelCount++] = {
          t, static_cast<int16_t>(constrain(x - width / 2, left + 2, right - width)), baseline,
          width};
    }
  }
  auto touchesTemperatureLabel = [&](int16_t cx, int16_t tip) {
    for (uint8_t i = 0; i < temperatureLabelCount; i++) {
      const TemperatureLabel &label = temperatureLabels[i];
      if (cx + 5 >= label.left - 3 && cx - 5 <= label.left + label.width + 3 &&
          tip + 2 >= label.baseline - 20 && tip - 13 <= label.baseline + 3)
        return true;
    }
    return false;
  };

  // A dotted line at midnight; rain drawn later covers it.
  int midnight = -1;
  for (uint8_t i = 1; connected && i < hourly.count; i++)
    if (hourly.hours[i].time.substring(11, 13) == "00") {
      midnight = i;
      break;
    }
  const int16_t midnightX = midnight > 0 ? lroundf(pointX(midnight)) : 0;
  if (midnight > 0)
    for (int16_t y = top; y < bottom; y += 3) canvas.drawPixel(midnightX, y, 0);

  // Rain hangs from the chart top: a solid rounded cloud base with staggered
  // drops falling below it. The lowest drop's tip marks the rain chance.
  const int16_t barWidth = max<int16_t>(4, lroundf(step) - 8);
  auto rainHeight = [&](uint8_t i) -> int16_t {
    const HourForecast &hour = hourly.hours[i];
    if (!hour.hasRain) return 0;
    return span * constrain(static_cast<int>(lroundf(hour.rain)), 0, 100) / 100;
  };
  auto rainHead = [](int16_t height) -> int16_t {  // solid part of the curtain
    return height < 10 ? height : max<int16_t>(4, lroundf(height * 0.4f));
  };
  auto barLeft = [&](uint8_t i) -> int16_t {
    return lroundf(pointX(i - 0.5f)) - barWidth / 2;
  };

  // The wettest hour's "mm" label is placed before the rain so no drop is hidden:
  //  1. under its curtain, if no drop or cloud base of the bars it spans is touched;
  //  2. else as white text on a black pill inside the cloud bases, if every rainy
  //     bar it spans has a base at least as deep as the pill;
  //  3. else under the deepest base it spans, skipping drops that would touch it.
  auto forEachDrop = [&](uint8_t i, auto &&visit) {
    const int16_t height = rainHeight(i);
    if (height < 10) return;
    const int16_t x = barLeft(i), head = rainHead(height);
    // Rows every 11 px up from the end: one centred drop, then a pair, alternating.
    uint8_t row = 0;
    for (int16_t tip = top + height; row == 0 || tip > top + head + 11; tip -= 11, row++) {
      if (row % 2 == 0) {
        visit(x + barWidth / 2, tip);
      } else {
        visit(x + 6, tip);
        visit(x + barWidth - 7, tip);
      }
    }
  };
  float millimetres[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++) millimetres[i] = hourly.hours[i].precipitation;
  const int wettest = Insights::peakIndex(millimetres, hourly.count, 1);
  const bool hasRainLabel =
      wettest > 0 && millimetres[wettest] >= 0.3f && hourly.hours[wettest].hasRain;
  constexpr int16_t PILL_DEPTH = 22;  // pill rows below the chart top
  char rainText[16] = "";
  bool invertedLabel = false, skipDrops = false, showRainLabel = hasRainLabel;
  int16_t labelLeft = 0, labelBaseline = 0;
  int16_t boxLeft = 0, boxTop = 0, boxRight = -1, boxBottom = -1;
  auto touchesBox = [&](int16_t cx, int16_t tip) {
    return cx + 5 >= boxLeft && cx - 5 <= boxRight && tip + 2 >= boxTop &&
           tip - 13 <= boxBottom;
  };
  if (hasRainLabel) {
    snprintf(rainText, sizeof(rainText), "%.1f mm", millimetres[wettest]);
    const int16_t width = textWidth(rainText, &FreeSans12pt7b);
    auto place = [&](int16_t candidate) {
      labelLeft = constrain(candidate, left + 3, right - width - 3);
      invertedLabel = skipDrops = false;
      boxLeft = labelLeft - 4;
      boxRight = labelLeft + width + 4;
      auto spanned = [&](uint8_t i) {
        const int16_t bx = barLeft(i);
        return bx + barWidth + 2 >= boxLeft && bx - 2 <= boxRight;
      };
      int16_t baseFloor = top;  // deepest cloud base under the label
      bool pillFits = true;
      for (uint8_t i = 1; i < hourly.count; i++) {
        if (!spanned(i)) continue;
        const int16_t height = rainHeight(i);
        baseFloor = max<int16_t>(baseFloor, top + rainHead(height));
        if (height > 0 && rainHead(height) < PILL_DEPTH) pillFits = false;
      }
      labelBaseline = max<int16_t>(top + rainHeight(wettest) + 22, baseFloor + 22);
      boxTop = labelBaseline - 18;
      boxBottom = labelBaseline + 3;
      bool clear = boxBottom <= bottom - 1;
      for (uint8_t i = 1; clear && i < hourly.count; i++)
        if (spanned(i))
          forEachDrop(i, [&](int16_t cx, int16_t tip) { clear = clear && !touchesBox(cx, tip); });
      if (!clear && pillFits) {
        invertedLabel = true;
        boxTop = top + 1;
        boxBottom = top + PILL_DEPTH - 1;
        labelBaseline = top + 18;
      } else if (!clear) {
        skipDrops = true;
        labelBaseline = baseFloor + 22;
        boxTop = labelBaseline - 18;
        boxBottom = labelBaseline + 3;
      }
      for (uint8_t i = 0; i < temperatureLabelCount; i++) {
        const TemperatureLabel &label = temperatureLabels[i];
        if (boxRight + 2 >= label.left - 3 && boxLeft - 2 <= label.left + label.width + 3 &&
            boxBottom + 2 >= label.baseline - 20 && boxTop - 2 <= label.baseline + 3)
          return false;
      }
      return true;
    };
    // Centred on the wettest hour, else shifted up to three hours to clear a temperature label.
    const int16_t centred = lroundf(pointX(wettest - 0.5f)) - width / 2;
    bool placed = place(centred);
    for (int k = 1; !placed && k <= 3; k++)
      placed = place(centred + lroundf(k * step)) || place(centred - lroundf(k * step));
    if (!placed) {
      showRainLabel = false;
      invertedLabel = skipDrops = false;
    }
  }
  auto drawDrop = [&](int16_t cx, int16_t tip) {  // tip is the drop's lowest pixel
    if (skipDrops && touchesBox(cx, tip)) return;
    if (touchesTemperatureLabel(cx, tip)) return;
    canvas.fillTriangle(cx, tip - 11, cx - 3, tip - 4, cx + 3, tip - 4, 0);
    canvas.fillCircle(cx, tip - 3, 3, 0);
  };
  for (uint8_t i = 1; i < hourly.count; i++) {
    const int16_t height = rainHeight(i);
    if (height <= 0) continue;
    const int16_t x = barLeft(i);
    canvas.fillRect(x - 2, top, barWidth + 4, min<int16_t>(height + 4, bottom - top), 1);
    if (height < 10) {
      canvas.fillRoundRect(x, top, barWidth, height + 1, min<int16_t>(3, height / 2), 0);
      continue;
    }
    const int16_t head = rainHead(height);
    canvas.fillRoundRect(x, top, barWidth, head + 1, 4, 0);
    canvas.fillRect(x, top, barWidth, 5, 0);
    forEachDrop(i, drawDrop);
  }
  canvas.drawFastHLine(left - 6, top - 1, right - left + 12, 0);

  // Pressure uses its own 24-hour window ending at the latest reading.
  const Pressure::History &pressure = data.pressure;
  const bool hasPressure = Pressure::measured(pressure, Pressure::HOURS - 1);
  const float pressureStep = static_cast<float>(right - left) / (Pressure::HOURS - 1);
  float pressureLow = 2000, pressureHigh = 0;
  if (hasPressure) {
    for (uint8_t i = 0; i < Pressure::HOURS; i++) {
      if (!Pressure::measured(pressure, i)) continue;
      pressureLow = min(pressureLow, pressure.hPa[i]);
      pressureHigh = max(pressureHigh, pressure.hPa[i]);
    }
    Pressure::range(pressureLow, pressureHigh);
  }
  const int16_t pressureTop = top + 6, pressureBottom = bottom - 6;
  auto pressureY = [&](float p) {
    return pressureBottom - (p - pressureLow) * (pressureBottom - pressureTop) /
                                (pressureHigh - pressureLow);
  };
  if (hasPressure) {
    // Solid centre and dashed edges distinguish pressure from temperature.
    int dash = 0;
    for (uint8_t i = 1; i < Pressure::HOURS; i++) {
      if (!Pressure::hasSegment(pressure, i)) continue;
      const float x0 = left + (i - 1) * pressureStep, y0 = pressureY(pressure.hPa[i - 1]);
      const float x1 = left + i * pressureStep, y1 = pressureY(pressure.hPa[i]);
      const float length = max(0.5f, sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)));
      const float nx = -(y1 - y0) / length, ny = (x1 - x0) / length;
      const int steps = max(1, static_cast<int>(ceilf(max(fabsf(x1 - x0), fabsf(y1 - y0)))));
      for (int s = 0; s < steps; s++, dash++) {
        const float t = static_cast<float>(s) / steps;
        const float x = x0 + (x1 - x0) * t, y = y0 + (y1 - y0) * t;
        canvas.drawPixel(lroundf(x), lroundf(y), 0);
        if (dash % 9 >= 5) continue;
        canvas.drawPixel(lroundf(x + nx), lroundf(y + ny), 0);
        canvas.drawPixel(lroundf(x - nx), lroundf(y - ny), 0);
      }
      if (!Pressure::measured(pressure, i + 1)) canvas.drawPixel(lroundf(x1), lroundf(y1), 0);
    }
  }

  if (hasTemperatures) {
    // Two passes: a white halo keeps the line readable where it crosses bars.
    for (uint8_t pass = 0; pass < 2; pass++) {
      bool previous = false;
      float previousX = 0, previousY = 0;
      for (uint8_t i = 0; i < hourly.count; i++) {
        const HourForecast &hour = hourly.hours[i];
        if (!hour.hasTemperature) {
          previous = false;
          continue;
        }
        const float x = pointX(i), y = pointY(hour.temperature);
        if (previous) thickLine(previousX, previousY, x, y, pass ? 4 : 8, pass ? 0 : 1);
        previous = true;
        previousX = x;
        previousY = y;
      }
    }
  }

  if (connected)
    drawDaylightLabels(light, bottom);
  else
    drawText("Forecast time gap", W / 2, bottom + DAYLIGHT_LABEL_OFFSET,
             &FreeSans12pt7b, Align::Center);

  for (uint8_t i = 0; i < hourly.count; i++)
    if (i % 3 == 0 || i == hourly.count - 1)
      drawText(hourly.hours[i].time.substring(11, 13), lroundf(pointX(i)), 523,
               &FreeSans12pt7b, Align::Center);

  // Scale markers in the right gutter: rain hangs from the top, cloud rises from the floor.
  drawMiniIcon(0, right + 14, top + 2, 14);
  if (hasCloud) drawWeatherIcon(WeatherCodes::Family::Overcast, true, right + 12, bottom - 18, 17);

  // Labels for the coming high and low and for the wettest hour.
  for (uint8_t i = 0; i < temperatureLabelCount; i++) {
    const TemperatureLabel &label = temperatureLabels[i];
    canvas.fillRect(label.left - 3, label.baseline - 20, label.width + 6, 24, 1);
    drawTemperature(label.t, label.left, label.baseline, &FreeSansBold12pt7b, Align::Left, 1, 3);
  }
  if (showRainLabel && invertedLabel) {
    canvas.fillRoundRect(boxLeft, boxTop, boxRight - boxLeft + 1, boxBottom - boxTop + 1, 5, 0);
    drawText(rainText, labelLeft, labelBaseline, &FreeSans12pt7b, Align::Left, 1, 1);
  } else if (showRainLabel) {
    canvas.fillRect(boxLeft, boxTop, boxRight - boxLeft + 1, boxBottom - boxTop + 1, 1);
    drawText(rainText, labelLeft, labelBaseline, &FreeSans12pt7b);
  }

  // The latest pressure at the right end of its line and the new day's name by
  // the midnight line, each on a white box placed clear of the other marks.
  struct Box {
    int16_t x0, y0, x1, y1;
  };
  Box taken[2];
  uint8_t takenCount = 0;
  auto overlaps = [](const Box &a, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
    return x1 >= a.x0 && x0 <= a.x1 && y1 >= a.y0 && y0 <= a.y1;
  };
  auto clearLabels = [&](const Box &b) {
    if (b.x0 < left + 2 || b.x1 > right || b.y0 < top + 1 || b.y1 > bottom - 2) return false;
    for (uint8_t i = 0; i < temperatureLabelCount; i++) {
      const TemperatureLabel &label = temperatureLabels[i];
      if (overlaps(b, label.left - 3, label.baseline - 20, label.left + label.width + 3,
                   label.baseline + 4))
        return false;
    }
    if (showRainLabel && overlaps(b, boxLeft, boxTop, boxRight, boxBottom)) return false;
    for (uint8_t i = 0; i < takenCount; i++)
      if (overlaps(b, taken[i].x0 - 4, taken[i].y0, taken[i].x1 + 4, taken[i].y1)) return false;
    return true;
  };
  auto clear = [&](const Box &b) {
    if (!clearLabels(b)) return false;
    for (uint8_t i = 1; i < hourly.count; i++) {
      const int16_t height = rainHeight(i);
      if (height > 0 && overlaps(b, barLeft(i) - 2, top, barLeft(i) + barWidth + 2,
                                 top + height + 4))
        return false;
    }
    for (int16_t x = b.x0 - 3; hasTemperatures && x <= b.x1 + 3; x++) {
      const float f = constrain((x - left) / step, 0.0f, hourly.count - 1.0f);
      const uint8_t i = min<int>(hourly.count - 2, static_cast<int>(f));
      if (hourly.count < 2 || !hourly.hours[i].hasTemperature ||
          !hourly.hours[i + 1].hasTemperature)
        continue;
      const float t = hourly.hours[i].temperature +
          (hourly.hours[i + 1].temperature - hourly.hours[i].temperature) * (f - i);
      const float y = pointY(t);
      if (y + 5 >= b.y0 && y - 5 <= b.y1) return false;
    }
    return true;
  };
  auto boxedText = [&](const Box &b, const String &text, int16_t baseline, const GFXfont *font) {
    canvas.fillRect(b.x0, b.y0, b.x1 - b.x0 + 1, b.y1 - b.y0 + 1, 1);
    drawText(text, b.x0 + 3, baseline, font);
    taken[takenCount++] = b;
  };
  if (hasPressure) {
    // The latest value, with an arrow for the three-hour tendency (rising,
    // falling or steady) once measured, beside the line near its right end:
    // above or below it, moving left up to four hours to stay clear of other marks.
    const float latest = pressure.hPa[Pressure::HOURS - 1];
    const Pressure::Tendency tendency = Pressure::tendency(pressure);
    const int16_t marker = tendency == Pressure::Tendency::Unknown ? 0 : 14;
    const String value = String(static_cast<int>(lroundf(latest)));
    bool placed = false;
    for (const GFXfont *font : {&FreeSansBold12pt7b, &FreeSans9pt7b}) {
      const bool large = font == &FreeSansBold12pt7b;
      const int16_t width = marker + textWidth(value, font) + 6;
      for (int k = 0; k <= 4 && !placed; k++) {
        const uint8_t i = Pressure::HOURS - 1 - k;
        if (!Pressure::measured(pressure, i)) break;
        const int16_t boxRight = lroundf(right - k * pressureStep);
        const int16_t y = lroundf(pressureY(pressure.hPa[i]));
        for (int16_t baseline : {static_cast<int16_t>(y - 5),
                                 static_cast<int16_t>(y + (large ? 24 : 18))}) {
          const Box b = {static_cast<int16_t>(boxRight - width),
                         static_cast<int16_t>(baseline - (large ? 20 : 15)),
                         boxRight, static_cast<int16_t>(baseline + 3)};
          if (!clear(b)) continue;
          canvas.fillRect(b.x0, b.y0, b.x1 - b.x0 + 1, b.y1 - b.y0 + 1, 1);
          if (marker) drawTendencyArrow(tendency, b.x0 + 8, baseline - (large ? 8 : 6));
          drawText(value, b.x0 + 3 + marker, baseline, font);
          taken[takenCount++] = b;
          placed = true;
          break;
        }
      }
      if (placed) break;
    }
  }
  if (midnight > 0) {
    const String day = weekdayName(hourly.hours[midnight].time);
    const int16_t width = textWidth(day, &FreeSansBold12pt7b) + 6;
    bool done = false;
    for (int16_t baseline = top + 22; !done && baseline <= bottom - 5; baseline += 3) {
      for (int16_t x0 : {static_cast<int16_t>(midnightX + 3),
                         static_cast<int16_t>(midnightX - 3 - width)}) {
        const Box b = {x0, static_cast<int16_t>(baseline - 19), static_cast<int16_t>(x0 + width),
                       static_cast<int16_t>(baseline + 4)};
        if (clear(b)) {
          boxedText(b, day, baseline, &FreeSansBold12pt7b);
          done = true;
          break;
        }
      }
    }
  }
}

static void drawOutdoorIcon(OutdoorActivity::Status status, int16_t x, int16_t y,
                            float scale = 1) {
  using OutdoorActivity::Status;
  const IconGrid g = {x, y, scale};
  auto line = [&](int x0, int y0, int x1, int y1) {
    thickLine(g.px(x0), g.py(y0), g.px(x1), g.py(y1), g.len(4));
  };
  auto triangle = [&](int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color = 0) {
    canvas.fillTriangle(g.px(x0), g.py(y0), g.px(x1), g.py(y1), g.px(x2), g.py(y2), color);
  };
  auto rect = [&](int x0, int y0, int w, int h, uint16_t color = 0) {
    canvas.fillRect(g.px(x0), g.py(y0), g.len(w), g.len(h), color);
  };
  switch (status) {
    case Status::Go: {
      canvas.fillCircle(g.px(16), g.py(8), g.len(4), 0);
      line(15, 16, 12, 26);
      line(15, 16, 8, 20);
      line(8, 20, 5, 25);
      line(15, 16, 21, 22);
      line(21, 22, 26, 22);
      line(12, 26, 20, 32);
      line(20, 32, 23, 39);
      line(12, 26, 10, 33);
      line(10, 33, 4, 39);
      triangle(34, 10, 26, 30, 42, 30);
      line(34, 29, 34, 38);
      break;
    }
    case Status::Unavailable:
      for (int r = g.len(18); r <= g.len(20); r++)
        canvas.drawCircle(g.px(22), g.py(22), r, 0);
      line(15, 22, 29, 22);
      break;
    case Status::Layer:
      rect(12, 9, 20, 30);
      triangle(12, 9, 2, 26, 12, 31);
      triangle(32, 9, 42, 26, 32, 31);
      triangle(17, 9, 27, 9, 22, 16, 1);
      rect(21, 16, 2, 22, 1);
      break;
    case Status::Rain:
      canvas.fillCircle(g.px(22), g.py(21), g.len(19), 0);
      rect(3, 22, 39, 19, 1);
      line(22, 18, 22, 34);
      line(22, 34, 26, 39);
      line(26, 39, 32, 37);
      break;
    case Status::Wind:
      line(4, 13, 28, 13);
      line(28, 13, 33, 9);
      line(33, 9, 30, 5);
      line(7, 23, 34, 23);
      line(34, 23, 40, 18);
      line(4, 32, 25, 32);
      line(25, 32, 29, 36);
      line(29, 36, 25, 40);
      break;
    case Status::Heat:
      for (int i = 0; i < g.len(1); i++)
        canvas.drawRoundRect(g.px(16) + i, g.py(3) + i, g.len(13) - 2 * i,
                             g.len(32) - 2 * i, g.len(6) - i, 0);
      canvas.fillCircle(g.px(22), g.py(33), g.len(9), 0);
      line(22, 12, 22, 32);
      line(33, 12, 38, 12);
      line(33, 19, 38, 19);
      break;
    case Status::Storm:
      triangle(25, 2, 9, 25, 26, 25);
      triangle(18, 19, 35, 19, 16, 42);
      break;
  }
}

static const char *temperatureTagText(OutdoorActivity::TemperatureTag tag) {
  using OutdoorActivity::TemperatureTag;
  switch (tag) {
    case TemperatureTag::Freezing: return "Freezing";
    case TemperatureTag::Cold: return "Cold";
    case TemperatureTag::Chilly: return "Chilly";
    case TemperatureTag::Warm: return "Warm";
    case TemperatureTag::Hot: return "Hot";
    case TemperatureTag::ExtremeHeat: return "Extreme heat";
    case TemperatureTag::None: return nullptr;
  }
  return nullptr;
}

// Icons for the next-hour figures, designed on an 18 px grid and scaled to `size`:
// 0 rain drop, 1 thermometer, 2 wind.
static void drawMiniIcon(int kind, int16_t x, int16_t y, int16_t size = 18) {
  const float f = size / 18.0f;
  auto px = [&](float v) { return static_cast<int16_t>(lroundf(v * f)); };
  const float stroke = fmaxf(2, 2 * f);
  switch (kind) {
    case 0:
      canvas.fillTriangle(x + px(9), y, x + px(3), y + px(10), x + px(15), y + px(10), 0);
      canvas.fillCircle(x + px(9), y + px(11), px(6), 0);
      canvas.fillCircle(x + px(7), y + px(12), px(2), 1);
      break;
    case 1:
      canvas.drawRoundRect(x + px(5), y, px(9), px(13), px(4), 0);
      canvas.drawRoundRect(x + px(5) + 1, y + 1, px(9) - 2, px(13) - 2, px(4) - 1, 0);
      canvas.fillCircle(x + px(9), y + px(13), px(5), 0);
      thickLine(x + px(9), y + px(4), x + px(9), y + px(12), stroke * 0.75f);
      break;
    default:
      thickLine(x + px(1), y + px(5), x + px(13), y + px(5), stroke);
      thickLine(x + px(13), y + px(5), x + px(15), y + px(2), stroke);
      thickLine(x + px(1), y + px(10), x + px(16), y + px(10), stroke);
      thickLine(x + px(1), y + px(15), x + px(11), y + px(15), stroke);
      thickLine(x + px(11), y + px(15), x + px(13), y + px(18), stroke);
      break;
  }
}

// --- Outside panel, alert bar and middle band -------------------------------

static constexpr int16_t PANEL_LEFT = 410, PANEL_TOP = 62, PANEL_BOTTOM = 252, PANEL_RADIUS = 18;
static constexpr int16_t ALERT_TOP = 262, ALERT_HEIGHT = 30, ALERT_GAP = 8;
static constexpr int16_t BAND_TOP = 300, CHART_RULE = 354, CHART_BOTTOM = 468;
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
  // The arrow still shows the direction when its name does not fit.
  if (total > right - left && suffix.length()) {
    suffix = String();
    measure();
  }
  const float gap = max(0.0f, (right - left - total) / 2.0f);
  float x = left;
  for (uint8_t i = 0; i < 3; i++) {
    const int16_t cell = lroundf(x);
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

static void drawOutdoorPanel(const Dashboard &data, bool expanded = false) {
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
    drawPanelMetrics(data, inner, right, top + 129);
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
static int16_t drawAlertBar(const Dashboard &data, bool draw = true, bool *none = nullptr,
                            int16_t top = ALERT_TOP) {
  if (none) *none = false;
  auto message = [&](const char *text) {
    if (draw) drawText(text, 28, top + 22, &FreeSans12pt7b);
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
  auto pillWidth = [](const String &label) { return textWidth(label, &FreeSansBold12pt7b) + 22; };
  int16_t widths[Insights::MAX_ALERTS];
  for (uint8_t i = 0; i < alerts.count; i++) widths[i] = pillWidth(alerts.text[i]);
  const uint8_t placed = Insights::fitRow(widths, alerts.count, W - 56, ALERT_GAP,
      [&](uint8_t hidden) { return pillWidth("+" + String(hidden)); });
  int16_t x = 28;
  auto pill = [&](const String &label, int16_t width) {
    if (draw) {
      canvas.fillRoundRect(x, top, width, ALERT_HEIGHT, ALERT_HEIGHT / 2, 0);
      drawText(label, x + width / 2, top + 21, &FreeSansBold12pt7b, Align::Center, 1, 1);
    }
    x += width + ALERT_GAP;
  };
  for (uint8_t i = 0; i < placed; i++) pill(alerts.text[i], widths[i]);
  if (placed < alerts.count) {
    const String more = "+" + String(alerts.count - placed);
    pill(more, pillWidth(more));
    return W;
  }
  return x - ALERT_GAP;
}

// Index of the day whose sunshine and daylight are shown: tomorrow after sunset.
static uint8_t sunDayIndex(const WeatherReport &weather) {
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
static int16_t drawDayCards(const WeatherReport &weather, const Calendar::Events &events,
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

// Taller "poster" cards spanning the alert row and the band, used when the alerts
// end before them: line 1 = large name + rain chance, line 2 = large icon beside a
// large high with the low under it.
static constexpr int16_t POSTER_GAP = 22, POSTER_ALERT_SPACE = 16;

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

static int16_t posterLeft(const WeatherReport &weather, const Calendar::Events &events) {
  int16_t total = POSTER_GAP * (DISPLAYED_DAYS - 1);
  for (uint8_t i = 0; i < DISPLAYED_DAYS; i++) {
    Calendar::Icon icons[2];
    uint8_t count;
    total += posterCardWidth(weather, events, i, icons, count);
  }
  return W - 28 - total;
}

static int16_t drawPosterCards(const WeatherReport &weather, const Calendar::Events &events,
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
};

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

static void drawOutsideTiles(const Dashboard &data) {
  constexpr int16_t left = 28, right = W - 28, top = 365;
  constexpr int16_t cell = (right - left) / 5;
  const OutdoorMetrics metrics = outdoorMetrics(data);
  const auto readings = weatherTileReadings(data, true);
  const float uv = data.weather.uvIndex;
  const String labels[] = {"Rain chance", "Peak wind", "Humidity", "UV now", "US AQI"};
  String values[] = {
      metrics.values[0], metrics.values[1], metrics.values[2],
      isfinite(uv) ? String(lroundf(uv)) : String("--"),
      isfinite(readings.airNow) ? String(lroundf(readings.airNow)) : String("--")};
  const auto fitText = [&](const String &text, int16_t x, int16_t baseline,
                           const GFXfont *preferred, const GFXfont *small) {
    const GFXfont *font = textWidth(text, preferred) <= cell - 12 ? preferred : small;
    if (textWidth(text, font) <= cell - 12) drawText(text, x, baseline, font);
  };
  for (uint8_t i = 0; i < 5; i++) {
    const int16_t x = left + i * cell;
    if (i) canvas.drawFastVLine(x - 9, top - 4, 103, 0);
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
    if (textWidth(values[i], font) > left + (i + 1) * cell - 10 - valueX)
      font = &FreeSansBold12pt7b;
    drawText(values[i], valueX, top + 51, font);
  }
  fitText("Next hour", left, top + 77, &FreeSans9pt7b, &FreeSans9pt7b);
  const String windDetail = data.weather.available &&
      isfinite(data.weather.gustKmh) ? "Gust " + String(lroundf(data.weather.gustKmh)) + " km/h" :
                                      String("km/h");
  fitText(windDetail, left + cell, top + 77, &FreeSans9pt7b, &FreeSans9pt7b);
  fitText("Current", left + 2 * cell, top + 77, &FreeSans9pt7b, &FreeSans9pt7b);
  fitText(Insights::uvCategory(uv), left + 3 * cell, top + 77, &FreeSans9pt7b, &FreeSans9pt7b);
  fitText(Insights::aqiCategory(readings.airNow), left + 4 * cell, top + 77,
          &FreeSans9pt7b, &FreeSans9pt7b);
  if (readings.uvPeakHour >= 0) {
    const String clock = data.hourly.hours[readings.uvPeakHour].time.substring(11, 16);
    const String detail = readings.uvPeak >= 1 ?
        "Peak " + String(lroundf(readings.uvPeak)) + " at " + clock : String("Forecast peak <1");
    fitText(detail, left + 3 * cell, top + 101, &FreeSans9pt7b, &FreeSans9pt7b);
  }
  if (readings.airTrendHour > 0) {
    const String &time = data.hourly.hours[readings.airTrendHour].time;
    const int16_t x = left + 4 * cell;
    const String detail = String(lroundf(readings.airTrend)) + " " +
                          tileTime(data.weather, time, "at ", false, true);
    if (textWidth(detail, &FreeSans9pt7b) <= cell - 29) {
      drawTrendTriangle(x, top + 94, readings.airTrend > readings.airNow);
      drawText(detail, x + 17, top + 101, &FreeSans9pt7b);
    }
  }
}

static void drawOutsideNote(const Dashboard &data) {
  if (data.outdoor.status == OutdoorActivity::Status::Unavailable ||
      data.weather.stale || data.hourly.stale) return;
  OutdoorActivity::Window window(data.weather.observedAt.c_str());
  float gust = data.weather.gustKmh;
  for (uint8_t i = 0; i < data.hourly.count; i++) {
    const HourForecast &hour = data.hourly.hours[i];
    if (window.bucketIndex(DataParse::minuteOf(hour.time.c_str())) >= 0)
      gust = fmaxf(gust, hour.gust);
  }
  const auto *sun = Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS, window.start);
  char note[32];
  Insights::outdoorNote(gust, data.air.aqi, window.start, sun ? sun->set : -1, note, sizeof(note));
  if (note[0]) drawText(note, 28, 515, &FreeSansBold9pt7b);
}

// Tall tiles take the alert row too: a large value, then the category and a
// detail line, spread over left..right at least `gap` apart. Returns false,
// drawing nothing, if they do not fit.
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
    if (i) canvas.drawFastVLine(lroundf(x - (gap + spread) / 2), top + 6, 78, 0);
    x += widths[i] + gap + spread;
  }
  return true;
}

// UV peak, sunshine and air-quality tiles at the left, the next two days at the right:
// tall poster cards from the alert row down when `tall`, else two-line cards. Tiles
// grow into the alert row where its content (ending at `alertEnd`) leaves room; with
// `noWarnings` they may replace that row. Returns whether they replaced it.
static bool drawBand(const Dashboard &data, int16_t top, bool tall, int16_t alertEnd,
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
      tallTiles[tallCount++] = {TileKind::Uv, shortValue ? level : "UV " + level, ""};
    }
    if (isfinite(sunshine)) {
      categories[tallCount] = "sunshine";
      details[tallCount] = sunDay ? "tomorrow" : "today";
      tallTiles[tallCount++] = {TileKind::Sun, String(sunshine / 3600, 1) + " h", ""};
    }
    if (isfinite(airNow)) {
      const String index = String(static_cast<int>(lroundf(airNow)));
      categories[tallCount] = Insights::aqiCategory(airNow);
      if (shortValue) categories[tallCount] += " air";
      details[tallCount] =
          trend > 0 ? trendValue + " " + when(trend, "at ", verbose, terse) : String();
      tallTiles[tallCount++] = {TileKind::Air, shortValue ? index : "AQI " + index, ""};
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
                        readings.uvPeak >= 1 ? when(uvPeak, "at ", false) : String("low all day")};
    if (isfinite(sunshine) && compact < 3)
      tiles[count++] = {TileKind::Sun, String(sunshine / 3600, 1) + (compact ? " h" : " h sun"),
                        sunDay ? "tomorrow" : "today"};
    if (isfinite(airNow))
      tiles[count++] = {TileKind::Air, "AQI " + String(static_cast<int>(lroundf(airNow))),
                        Insights::aqiCategory(airNow)};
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
      if (i) canvas.drawFastVLine(lroundf(x - gap / 2), top + 4, 42, 0);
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
          canvas.drawFastVLine(split - gap / 2, top + 4, 42, 0);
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
      canvas.fillRoundRect(x + 1, mid - 8, swatch - 2, 6, 2, 0);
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
  int16_t end = drawText("NEXT 24 HOURS", 28, baseline, &FreeSansBold12pt7b);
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
  Insights::rainSummary(rain, clocks, hourly.count, text, sizeof(text), laterDay, laterChance);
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

// The top bar shared by every dashboard; only the title on the left differs.
static void drawTopBar(const Dashboard &data, const char *title) {
  drawHeader(data.weather, title, data.battery, data.fetch, &data.events, true);
}

static void drawDashboard(const Dashboard &data) {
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

static void drawOutsideView(const Dashboard &data) {
  drawTopBar(data, LOCATION);
  drawCurrent(data, true);
  drawOutdoorPanel(data, true);
  drawAlertBar(data, true, nullptr, 296);
  canvas.drawFastHLine(28, 343, W - 56, 0);
  drawOutsideTiles(data);
  canvas.drawFastHLine(28, 485, W - 56, 0);
  drawOutsideNote(data);
}

static void drawHourlyAlerts(const HourlyReport &hourly, const int64_t *minutes, int16_t left) {
  const GFXfont *font = &FreeSansBold9pt7b;
  if (hourly.stale) {
    drawText("STALE", W - 28, 84, font, Align::Right);
    return;
  }
  auto clock = [&](uint8_t i) {
    const String &time = hourly.hours[i].time;
    const String hour = time.substring(11, 16);
    return minutes[i] / Timeline::MINUTES_PER_DAY == minutes[0] / Timeline::MINUTES_PER_DAY ?
        hour : String(weekdayName(time)) + " " + hour;
  };
  Insights::Alerts alerts;
  auto addWindow = [&](const char *label, auto matches) {
    const auto window = HourlyView::firstWindow(minutes, hourly.count, matches);
    if (window.first < 0) return;
    if (window.first == window.last) {
      alerts.add("%s %s", label, clock(window.first).c_str());
    } else {
      const String &start = hourly.hours[window.first].time, &end = hourly.hours[window.last].time;
      const bool laterDay = minutes[window.first] / Timeline::MINUTES_PER_DAY !=
          minutes[0] / Timeline::MINUTES_PER_DAY;
      const String prefix = laterDay ? String(weekdayName(start)) + " " : String();
      alerts.add("%s %s%.2s-%.2s", label, prefix.c_str(), start.c_str() + 11, end.c_str() + 11);
    }
  };
  addWindow("Storms", [&](uint8_t i) {
    const HourForecast &hour = hourly.hours[i];
    return hour.hasCode && Timeline::precipitationHazard(hour.code) == Timeline::Hazard::Storm;
  });

  float rain[FORECAST_HOURS], aqi[FORECAST_HOURS], uv[FORECAST_HOURS];
  for (uint8_t i = 0; i < hourly.count; i++) {
    const HourForecast &hour = hourly.hours[i];
    rain[i] = minutes[i] >= 0 && hour.hasRain && HourlyView::validRain(hour.rain) ? hour.rain : NAN;
    aqi[i] = minutes[i] >= 0 ? hour.aqi : NAN;
    uv[i] = minutes[i] >= 0 ? hour.uv : NAN;
  }
  const int wet = Insights::peakIndex(rain, hourly.count);
  if (wet >= 0 && rain[wet] >= Insights::RAIN_LIKELY)
    alerts.add("Rain %.0f%% at %s", rain[wet], clock(wet).c_str());
  addWindow("Strong gusts", [&](uint8_t i) {
    const float gust = hourly.hours[i].gust;
    return HourlyView::validSpeed(gust) && gust >= Timeline::STRONG_GUST_KMH;
  });
  const int air = Insights::peakIndex(aqi, hourly.count);
  if (const char *label = air < 0 ? nullptr : Insights::airAlert(aqi[air]))
    alerts.add("%s %s", label, clock(air).c_str());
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

static void drawHourlyView(const Dashboard &data) {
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

static void drawSportView(const Dashboard &data) {
  drawTopBar(data, "ATP TOUR");
  const int64_t now = time(nullptr);
  const SportView::Fonts fonts = {&FreeSans12pt7b, &FreeSansBold12pt7b, &FreeSansBold18pt7b,
                                  &FreeSansBold24pt7b};
  SportView::draw(canvas, data.sport, data.feedProblems.sport, fonts,
                  Schedule::clockValid(now) ? now : 0,
                  data.weather.available ? utcOffset(data.weather, -1) : scheduleOffset);
}

static void drawSurfView(const Dashboard &data) {
  char title[Surf::PLACE + 8];
  snprintf(title, sizeof(title), "SURF%s%s", data.surf.place[0] ? " - " : "", data.surf.place);
  drawTopBar(data, title);
  const int64_t now = time(nullptr);
  const SurfView::Fonts fonts = {&FreeSans9pt7b, &FreeSansBold9pt7b, &FreeSans12pt7b,
                                 &FreeSansBold12pt7b, &FreeSansBold18pt7b};
  SurfView::draw(canvas, data.surf, data.feedProblems.surf, fonts,
                 Schedule::clockValid(now) ? now : 0,
                 data.weather.available ? utcOffset(data.weather, -1) : scheduleOffset);
}

static void drawTrendsView(const Dashboard &data) {
  drawTopBar(data, "TRENDS");
  const TrendsView::Fonts fonts = {&FreeSans12pt7b, &FreeSansBold12pt7b,
                                   &FreeSansBold18pt7b, &FreeSansBold24pt7b,
                                   &HebrewSans};
  const int64_t now = time(nullptr);
  TrendsView::draw(canvas, data.trends, data.feedProblems.trends, fonts,
                   Schedule::clockValid(now) ? now : 0);
}

// Draws the view selected with the buttons in Navigation.
static void drawView(const Dashboard &data, Navigation::View view) {
  switch (view) {
    case Navigation::View::Dashboard: drawDashboard(data); break;
    case Navigation::View::Outside: drawOutsideView(data); break;
    case Navigation::View::Hourly: drawHourlyView(data); break;
    case Navigation::View::Sport: drawSportView(data); break;
    case Navigation::View::Surf: drawSurfView(data); break;
    case Navigation::View::Trends: drawTrendsView(data); break;
  }
}

static const char *viewName(Navigation::View view) {
  switch (view) {
    case Navigation::View::Dashboard: return "Weather";
    case Navigation::View::Outside: return "Outside";
    case Navigation::View::Hourly: return "Hourly";
    case Navigation::View::Sport: return "Sport";
    case Navigation::View::Surf: return "Surf";
    case Navigation::View::Trends: return "Trends";
  }
  return "Unknown";
}

// --- Refresh ---------------------------------------------------------------

static void publishDashboard(const Dashboard &data) {
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  dashboard = data;
  dashboardGeneration++;
  xSemaphoreGive(dashboardMutex);
}

static void markDashboardStale(Dashboard &data) {
  data.weather.stale = data.weather.available;
  data.hourly.stale = data.hourly.available;
}

// Other dashboards refresh only on the weather's wakes, so the refresh periods
// apply to all of them. The ATP digest is fetched on the wake that brings its
// age closest to an hour; a failure keeps the previous digest and is retried
// on the next wake. It does not affect the weather's retry ladder. A boot or
// Power refresh fetches it regardless of its age.
static void refreshSport(Dashboard &data) {
  const int64_t now = time(nullptr);
  const bool clock = Schedule::clockValid(now);
  if (!forceRefresh && clock &&
      !Sport::due(now, data.sport.fetchedAt,
                  Schedule::secondsToNextUpdate(now, scheduleOffset))) return;
  String body;
  Sport::Report report;
  int status;
  const bool fetched = fetchUrl(X3_SPORT_URL, body, false, &status);
  const bool parsed = fetched && Sport::parse(body.c_str(), report);
  data.feedProblems.sport =
      Sport::problemFor(true, fetched ? 200 : (status == 200 ? -1 : status), parsed);
  if (!parsed) {
    Serial.println("Sport: digest unavailable; keeping the previous one.");
    publishDashboard(data);
    return;
  }
  report.fetchedAt = clock ? now : 0;
  data.sport = report;
  publishDashboard(data);
}

// Fetched on the same wakes and with the same rule as the ATP digest; a
// failure keeps the previous surf digest and does not affect the retry ladder.
static void refreshSurf(Dashboard &data) {
  const int64_t now = time(nullptr);
  const bool clock = Schedule::clockValid(now);
  if (!forceRefresh && clock &&
      !Sport::due(now, data.surf.fetchedAt,
                  Schedule::secondsToNextUpdate(now, scheduleOffset))) return;
  String body;
  Surf::Report report;
  int status;
  const bool fetched = fetchUrl(X3_SURF_URL, body, false, &status);
  const bool parsed = fetched && Surf::parse(body.c_str(), report);
  data.feedProblems.surf =
      Sport::problemFor(true, fetched ? 200 : (status == 200 ? -1 : status), parsed);
  if (!parsed) {
    Serial.println("Surf: digest unavailable; keeping the previous one.");
    publishDashboard(data);
    return;
  }
  report.fetchedAt = clock ? now : 0;
  data.surf = report;
  publishDashboard(data);
}

// Trends refreshes on the same hourly weather wake as the other digest boards.
// A failed fetch keeps the last good report and never changes the weather retry
// ladder.
static void refreshTrends(Dashboard &data) {
  const int64_t now = time(nullptr);
  const bool clock = Schedule::clockValid(now);
  if (!forceRefresh && clock &&
      !Sport::due(now, data.trends.fetchedAt,
                  Schedule::secondsToNextUpdate(now, scheduleOffset))) return;
  String body;
  Trends::Report report;
  int status;
  const bool fetched = fetchUrl(X3_TRENDS_URL, body, false, &status);
  const bool parsed = fetched && Trends::parse(body.c_str(), report);
  data.feedProblems.trends =
      Sport::problemFor(true, fetched ? 200 : (status == 200 ? -1 : status), parsed);
  if (!parsed) {
    Serial.println("Trends: digest unavailable; keeping the previous one.");
    publishDashboard(data);
    return;
  }
  report.fetchedAt = clock ? now : 0;
  data.trends = report;
  publishDashboard(data);
}

// Returns NoNetwork without Wi-Fi and NoData when the current weather could not
// be fetched; other feeds failing alone still count as a successful refresh.
// The previous outlook (and its warnings) stays on screen until this refresh
// replaces it; it becomes unavailable only if the weather or hourly fetch fails.
static Schedule::Status refreshDashboard(Dashboard &data) {
  markDashboardStale(data);
  publishDashboard(data);
  if (!connectNetwork()) {
    data.outdoor = {};
    data.feedProblems = {Sport::Problem::NoNetwork, Sport::Problem::NoNetwork,
                         Sport::Problem::NoNetwork};
    return Schedule::Status::NoNetwork;
  }
  const bool freshWeather = fetchWeather(data.weather);
  if (freshWeather) {
    const int64_t fetchedAt = time(nullptr);
    if (Schedule::clockValid(fetchedAt)) {
      char local[17];
      const int offset = utcOffset(data.weather, DataParse::minuteOf(data.weather.observedAt.c_str()));
      Sport::localTimestamp(fetchedAt, offset, local, sizeof(local));
      data.weather.fetchedAt = local;
    }
    data.air = {};  // Must match the new weather time; refetched below.
    Pressure::record(data.pressure,
                     DataParse::minuteOf(data.weather.observedAt.substring(0, 16).c_str()),
                     data.weather.pressureHpa);
  }
  const bool freshHourly = fetchHourly(data.hourly);
  data.outdoor = freshWeather && freshHourly ? outdoorOutlook(data) : OutdoorActivity::Outlook{};
  if (freshWeather && freshHourly && !OutdoorActivity::hasCoveredHour(data.outdoor))
    Serial.printf("Outside: incomplete next-hour readings at %s.\n", data.weather.observedAt.c_str());
  publishDashboard(data);
  if (freshWeather || freshHourly) {
    const String weatherTime = freshWeather ? data.weather.observedAt : String();
    AirReport freshAir;
    data.outdoor.dustKnown = fetchAir(freshHourly ? &data.hourly : nullptr, weatherTime,
                                     data.outdoor.dusty, freshAir);
    if (freshWeather) data.air = freshAir;
    publishDashboard(data);
  }
  if (freshWeather) {
    fetchEvents(data.weather, data.events);
    publishDashboard(data);
  }
  refreshSport(data);
  refreshSurf(data);
  refreshTrends(data);
  return freshWeather ? Schedule::Status::Ok : Schedule::Status::NoData;
}

// Records a refresh outcome: success clears the failures; each failure moves
// one step along the retry ladder.
static void recordRefresh(Schedule::Status status, FetchStatus &fetch, int offset) {
  fetch = {};
  fetch.status = status;
  if (status == Schedule::Status::Ok) {
    fetchFailures = 0;
    return;
  }
  if (fetchFailures < 255) fetchFailures++;
  fetch.retryIn = Schedule::retrySeconds(fetchFailures);
  const int64_t now = time(nullptr);
  if (!Schedule::clockValid(now)) return;
  fetch.retryAt = now + fetch.retryIn;
  // No retries while refreshes are paused: wait for the first update after.
  if (Schedule::pausedAt(fetch.retryAt, offset)) {
    fetch.retryAt += Schedule::secondsToNextUpdate(fetch.retryAt, offset);
    fetch.retryIn = static_cast<uint32_t>(fetch.retryAt - now);
  }
}

// Seconds to sleep: until the retry after a failure, else until the next
// update minute; X3_SLEEP_SECONDS while the clock has never been set.
static uint64_t sleepSeconds() {
  const int64_t now = time(nullptr);
  const bool clock = Schedule::clockValid(now);
  if (fetchState.status != Schedule::Status::Ok) {
    if (clock && fetchState.retryAt > 0) return max<int64_t>(10, fetchState.retryAt - now);
    return Schedule::retrySeconds(fetchFailures);
  }
  return clock ? Schedule::secondsToNextUpdate(now, scheduleOffset) : X3_SLEEP_SECONDS;
}

static void refreshTask(void *) {
  const Schedule::Status status = refreshDashboard(refreshData);
  const int offset = refreshData.weather.available ? utcOffset(refreshData.weather, -1) :
                                                     scheduleOffset;
  recordRefresh(status, refreshData.fetch, offset);
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  scheduleOffset = offset;
  fetchState = refreshData.fetch;
  dashboard = refreshData;
  dashboardGeneration++;
  xSemaphoreGive(dashboardMutex);
  Serial.printf("Refresh status %u; failures %u; clock %lld; next attempt in %u s.\n",
                static_cast<unsigned>(status), fetchFailures,
                static_cast<long long>(time(nullptr)), static_cast<unsigned>(sleepSeconds()));
  Serial.printf("Refresh complete: free heap %u, minimum heap %u, "
                "worker stack free %u bytes.\n",
                ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                uxTaskGetStackHighWaterMark(nullptr));
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  refreshComplete = true;
  xSemaphoreGive(dashboardMutex);
  vTaskDelete(nullptr);
}

// --- Input, sleep and panel ------------------------------------------------

static void sampleButtons(QueueHandle_t queue) {
  const uint32_t now = millis();
  const int primary = analogRead(1), secondary = analogRead(2);
  // Diagnostic: log raw button readings for 15 s after start whenever the
  // decoded action changes, to show readings that drift without a press.
  static Navigation::Action loggedPrimary = Navigation::Action::None;
  static Navigation::Action loggedSecondary = Navigation::Action::None;
  static bool loggedFirst = false;
  const Navigation::Action rawPrimary = Navigation::decodePrimary(primary);
  const Navigation::Action rawSecondary = Navigation::decodeSecondary(secondary);
  if (now < 60000 && (!loggedFirst || rawPrimary != loggedPrimary ||
                      rawSecondary != loggedSecondary)) {
    Serial.printf("Buttons: ADC1 %d (%u), ADC2 %d (%u) at %lu ms.\n", primary,
                  static_cast<unsigned>(rawPrimary), secondary,
                  static_cast<unsigned>(rawSecondary), static_cast<unsigned long>(now));
    loggedFirst = true;
    loggedPrimary = rawPrimary;
    loggedSecondary = rawSecondary;
  }
  const Navigation::Action actions[] = {primaryButton.update(rawPrimary, now),
                                        secondaryButton.update(rawSecondary, now)};
  for (Navigation::Action action : actions) {
    if (action != Navigation::Action::None && xQueueSend(queue, &action, 0) != pdPASS)
      Serial.println("Navigation warning: button queue full; action dropped.");
  }
}

static void buttonTask(void *) {
  // Sleep between samples so SPI and network work can run on the same core.
  for (;;) {
    sampleButtons(buttonQueue);
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

static bool buttonsSampledInBackground = false;

static void pollButtons() {
  if (!buttonsSampledInBackground) sampleButtons(buttonQueue);
  Navigation::Action action;
  while (xQueueReceive(buttonQueue, &action, 0) == pdPASS) {
    interactiveSession = true;
    lastInteractionMillis = millis();
    const bool changed = Navigation::apply(navigation, action);
    Serial.printf("Navigation: action %u at %lu ms -> %s.\n", static_cast<unsigned>(action),
                  static_cast<unsigned long>(lastInteractionMillis), viewName(navigation.view));
    if (changed) redrawPending = true;
  }
}

static bool readGaugeWord(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(Battery::GAUGE_ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(Battery::GAUGE_ADDRESS, static_cast<uint8_t>(2)) < 2) {
    while (Wire.available()) Wire.read();
    return false;
  }
  const uint8_t low = Wire.read();
  value = low | static_cast<uint16_t>(Wire.read()) << 8;
  return true;
}

static Battery::Reading readBattery() {
  Battery::Reading reading;
  if (!Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000)) {
    Serial.println("Battery: I2C bus unavailable.");
    return reading;
  }
  Wire.setTimeOut(6);
  uint16_t charge = 0, current = 0;
  if (readGaugeWord(Battery::REG_STATE_OF_CHARGE, charge) &&
      readGaugeWord(Battery::REG_CURRENT, current))
    reading = Battery::decode(charge, current);
  Wire.end();
  if (Battery::known(reading))
    Serial.printf("Battery: %d%%, %d mA%s.\n", reading.percent,
                  static_cast<int16_t>(current), reading.charging ? ", charging" : "");
  else
    Serial.println("Battery: fuel gauge unavailable.");
  return reading;
}

static void holdPowerAwake() {
#if X3_HOLD_POWER_IN_SLEEP
  // Set the level before releasing a hold kept from sleep, so the pad never dips.
  gpio_set_level(PIN_POWER_HOLD, 1);
  gpio_set_direction(PIN_POWER_HOLD, GPIO_MODE_OUTPUT);
  gpio_hold_dis(PIN_POWER_HOLD);
#endif
}

static void holdPowerAsleep() {
#if X3_HOLD_POWER_IN_SLEEP
  gpio_set_level(PIN_POWER_HOLD, 1);
  gpio_hold_en(PIN_POWER_HOLD);
  gpio_deep_sleep_hold_en();
#endif
}

static void enterDeepSleep() {
  if (digitalRead(PIN_POWER) == LOW) return;
  if (sleepError && millis() - lastSleepErrorMillis < 5000) return;
  sleepError = false;
  const uint64_t seconds = sleepSeconds();
  esp_err_t result = esp_sleep_enable_timer_wakeup(seconds * 1000000ULL);
  if (result == ESP_OK)
    result = esp_deep_sleep_enable_gpio_wakeup(1ULL << PIN_POWER,
                                                ESP_GPIO_WAKEUP_GPIO_LOW);
  if (result != ESP_OK) {
    Serial.printf("Sleep error: could not configure wake sources: %s.\n",
                  esp_err_to_name(result));
    sleepError = true;
    lastSleepErrorMillis = millis();
    return;
  }
  if (dashboardMutex != nullptr) {
    xSemaphoreTake(dashboardMutex, portMAX_DELAY);
    saveRetainedDashboard(dashboard);
    Serial.printf("Retained save: weather %s, hourly %u, strings %s, checksum %08lx.\n",
                  dashboard.weather.available ? "available" : "unavailable",
                  static_cast<unsigned>(dashboard.hourly.count),
                  retainedStringsValid(retainedSnapshot.data) ? "valid" : "invalid",
                  static_cast<unsigned long>(retainedSnapshot.checksum));
    Sport::save(sportSnapshot, dashboard.sport);
    Surf::save(surfSnapshot, dashboard.surf);
    RetainedValue::save(trendsSnapshot, dashboard.trends);
    RetainedValue::save(feedProblemsSnapshot, dashboard.feedProblems);
    xSemaphoreGive(dashboardMutex);
  }
  if (buttonQueue && uxQueueMessagesWaiting(buttonQueue) != 0) return;
  if (hasShownNavigation) RetainedValue::save(navigationSnapshot, shownNavigation);
  if (WiFi.getMode() != WIFI_OFF && !WiFi.mode(WIFI_OFF))
    Serial.println("Sleep warning: Wi-Fi shutdown failed.");
  Serial.printf("Retained recheck before sleep: checksum %08lx (computed %08lx).\n",
                static_cast<unsigned long>(retainedSnapshot.checksum),
                static_cast<unsigned long>(Retained::checksum(retainedSnapshot.data)));
  dumpRtcMemory("sleep", reinterpret_cast<const uint8_t *>(RTC_MEMORY_START));
  Serial.printf("Sleeping for %u seconds; Power wakes the dashboard.\n",
                static_cast<unsigned>(seconds));
  Serial.flush();
  holdPowerAsleep();
  esp_deep_sleep_start();
}

static bool showCanvas() {
  static_assert(GLASS_W % 8 == 0, "Canvas rows must be whole bytes");
  uint8_t *frame = panel.getFrameBuffer();
  const size_t size = GLASS_W / 8 * GLASS_H;
  if (X3_ROTATE_CLOCKWISE) Landscape::rotate180(frame, size);
  Serial.printf("Display: full refresh starting at %lu ms; free heap %u.\n",
                static_cast<unsigned long>(millis()), ESP.getFreeHeap());
  const bool shown = panel.displayBufferChecked(EInkDisplay::FULL_REFRESH, true);
  if (X3_ROTATE_CLOCKWISE) Landscape::rotate180(frame, size);
  if (shown) {
    Serial.printf("Display: refresh call completed at %lu ms.\n",
                  static_cast<unsigned long>(millis()));
  } else {
    Serial.println("Display error: refresh failed; frame not marked shown.");
    lastDisplayFailureMillis = millis();
    if (++displayFailures >= MAX_DISPLAY_FAILURES)
      Serial.println("Display error: retry limit reached; retrying on the next wake.");
  }
  return shown;
}

static void haltDiagnostic(const char *error) {
  for (;;) {
    Serial.printf("Diagnostic halted: %s\n", error);
    delay(5000);
  }
}

static void initializeDisplay() {
  if (!BoardConfig::selectDevice(BoardConfig::Board::XteinkX3))
    haltDiagnostic("X3 board profile unavailable.");
  uint8_t version[5] = {};
  const auto verdict = freeink::detectXteinkDisplayController(version);
  Serial.printf("Display probe: VER %02X %02X %02X; verdict %u; BUSY timeout %s.\n",
                version[0], version[1], version[2], static_cast<unsigned>(verdict),
                freeink::getXteinkDisplayProbeDiag().busyTimedOut ? "yes" : "no");
  if (verdict == freeink::DisplayControllerVerdict::Inconclusive)
    haltDiagnostic("Display controller probe inconclusive; no waveform sent.");
  if (verdict == freeink::DisplayControllerVerdict::Uc81xxConfirmed &&
      !BoardConfig::selectDevice(BoardConfig::Board::XteinkX3Uc8279))
    haltDiagnostic("UC8279 X3 board profile unavailable.");
  panel.setDisplayX3();
  panel.begin();
  if (!panel.framebufferReady())
    haltDiagnostic("Display framebuffer allocation failed.");
  canvas.useBuffer(panel.getFrameBuffer());
  Serial.printf("Display driver: %s; free heap %u.\n",
                panel.getControllerName(), ESP.getFreeHeap());
}

static void showStartingScreen() {
  canvas.fillScreen(1);
  canvas.setFont(nullptr);
  canvas.setTextColor(0);
  canvas.setTextWrap(false);
  canvas.setTextSize(3);
  canvas.setCursor(30, 80);
  canvas.println("X3 DASHBOARD");
  canvas.setTextSize(2);
  canvas.setCursor(30, 130);
  canvas.println("Starting...");
  if (showCanvas()) {
    // The retained dashboard is no longer on the glass after a cold start.
    navigationSnapshot.magic = 0;
  }
}

void setup() {
  memcpy(rtcAtSetup, reinterpret_cast<const void *>(RTC_MEMORY_START), sizeof(rtcAtSetup));
  holdPowerAwake();
  Serial.begin(115200);
  Serial.printf("X3 landscape dashboard boot; reset reason %d, wake cause %d.\n",
                static_cast<int>(esp_reset_reason()),
                static_cast<int>(esp_sleep_get_wakeup_cause()));
  pinMode(PIN_POWER, INPUT_PULLUP);
  analogReadResolution(12);
  initializeDisplay();
  dashboardMutex = xSemaphoreCreateMutex();
  if (dashboardMutex == nullptr) {
    Serial.println("Fatal: could not create dashboard mutex.");
    return;
  }
  const esp_sleep_wakeup_cause_t wake = esp_sleep_get_wakeup_cause();
  const bool deepWake = wake == ESP_SLEEP_WAKEUP_TIMER || wake == ESP_SLEEP_WAKEUP_GPIO;
  if (!deepWake) showStartingScreen();
  const bool restored = deepWake && restoreRetainedDashboard(dashboard);
  const bool usableCache = restored && WakePlan::usableWeather(
      dashboard.weather.available, dashboard.hourly.available, dashboard.hourly.count);
  const bool sportRestored = deepWake && Sport::restore(sportSnapshot, dashboard.sport);
  const bool surfRestored = deepWake && Surf::restore(surfSnapshot, dashboard.surf);
  const bool trendsRestored = deepWake &&
      RetainedValue::restore(trendsSnapshot, dashboard.trends) &&
      Trends::valid(dashboard.trends);
  if (!trendsRestored) dashboard.trends = {};
  FeedProblems savedProblems;
  if (deepWake && RetainedValue::restore(feedProblemsSnapshot, savedProblems) &&
      savedProblems.sport <= Sport::Problem::BadData &&
      savedProblems.surf <= Sport::Problem::BadData &&
      savedProblems.trends <= Sport::Problem::BadData)
    dashboard.feedProblems = savedProblems;
  Navigation::State savedView;
  const bool viewRestored = deepWake && RetainedValue::restore(navigationSnapshot, savedView) &&
                            Navigation::valid(savedView);
  if (viewRestored) {
    navigation = shownNavigation = savedView;
    hasShownNavigation = true;
  }
  if (deepWake)
    Serial.printf("Wake: %s; retained dashboard %s; sport %s; surf %s; trends %s; view %s.\n",
                  wake == ESP_SLEEP_WAKEUP_TIMER ? "timer" : "Power",
                  restored ? "restored" : "unavailable",
                  sportRestored ? "restored" : "unavailable",
                  surfRestored ? "restored" : "unavailable",
                  trendsRestored ? "restored" : "unavailable",
                  viewRestored ? "restored" : "unavailable");
  dashboard.battery = readBattery();
  dashboard.fetch = fetchState;
  interactiveSession = wake == ESP_SLEEP_WAKEUP_GPIO;
  lastInteractionMillis = millis();
  const WakePlan::Wake kind = wake == ESP_SLEEP_WAKEUP_TIMER ? WakePlan::Wake::Timer :
                              wake == ESP_SLEEP_WAKEUP_GPIO ? WakePlan::Wake::Power :
                                                              WakePlan::Wake::Boot;
  static StaticQueue_t buttonQueueStorage;
  constexpr UBaseType_t BUTTON_QUEUE_LENGTH = 32;
  static uint8_t queuedButtons[BUTTON_QUEUE_LENGTH * sizeof(Navigation::Action)];
  buttonQueue = xQueueCreateStatic(BUTTON_QUEUE_LENGTH, sizeof(Navigation::Action),
                                  queuedButtons, &buttonQueueStorage);
  buttonsSampledInBackground =
      xTaskCreate(buttonTask, "dashboard-input", 3072, nullptr, 2, nullptr) == pdPASS;
  if (!buttonsSampledInBackground)
    Serial.println("Navigation error: input task unavailable; sampling between refreshes.");
  const WakePlan::Plan plan = WakePlan::plan(kind, usableCache, X3_REFRESH_ON_POWER != 0);
  Serial.printf("Refresh: %s.\n", !plan.refresh ? "none (retained data)" :
                                  plan.forceAll ? "all dashboards" : "scheduled");
  if (!plan.refresh) {
    refreshComplete = true;
    return;
  }
  forceRefresh = plan.forceAll;
  // No cached content to show yet: draw on navigation or when the worker finishes.
  if (interactiveSession && !usableCache && !dashboard.sport.available &&
      !dashboard.surf.available && !dashboard.trends.available)
    redrawPending = false;
  refreshData = dashboard;
  if (xTaskCreate(refreshTask, "dashboard-fetch", 12288, nullptr, 1, nullptr) != pdPASS) {
    Serial.println("Refresh error: could not start dashboard refresh task.");
    markDashboardStale(dashboard);
    recordRefresh(Schedule::Status::WorkerUnavailable, dashboard.fetch, scheduleOffset);
    fetchState = dashboard.fetch;
    redrawPending = true;
    refreshComplete = true;
  }
}

void loop() {
  if (dashboardMutex == nullptr) {
    enterDeepSleep();
    delay(1000);
    return;
  }
  pollButtons();
  const bool displayExhausted = displayFailures >= MAX_DISPLAY_FAILURES;
  const bool displayReady = !displayExhausted &&
      (displayFailures == 0 || millis() - lastDisplayFailureMillis >= DISPLAY_RETRY_MS);
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  const bool dataChanged = dashboardGeneration != renderedGeneration;
  // Each panel update is a slow full refresh, so a refresh started by Power
  // redraws once when it finishes, not after every feed; buttons still redraw.
  if (displayReady && (refreshComplete || interactiveSession) &&
      (redrawPending || (dataChanged && refreshComplete))) {
    if (displayFailures != 0) {
      xSemaphoreGive(dashboardMutex);
      panel.begin();  // Reset the controller before retrying a failed waveform.
      if (!panel.framebufferReady()) haltDiagnostic("Display framebuffer unavailable after reset.");
      canvas.useBuffer(panel.getFrameBuffer());
      xSemaphoreTake(dashboardMutex, portMAX_DELAY);
    }
    const uint32_t generation = dashboardGeneration;
    canvas.setFont(nullptr);
    canvas.setTextSize(1);
    canvas.setTextWrap(false);
    canvas.fillScreen(1);
    Serial.printf("Display: rendering %s.\n", viewName(navigation.view));
    drawView(dashboard, navigation.view);
    xSemaphoreGive(dashboardMutex);
    if (showCanvas()) {
      displayFailures = 0;
      renderedGeneration = generation;
      redrawPending = false;
      shownNavigation = navigation;
      hasShownNavigation = true;
    } else {
      redrawPending = true;
    }
  } else {
    xSemaphoreGive(dashboardMutex);
  }
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  const bool current = !redrawPending && dashboardGeneration == renderedGeneration;
  const bool ready = refreshComplete && (current || displayFailures >= MAX_DISPLAY_FAILURES) &&
      uxQueueMessagesWaiting(buttonQueue) == 0 &&
      (!interactiveSession || millis() - lastInteractionMillis >= X3_INTERACTIVE_IDLE_MS);
  xSemaphoreGive(dashboardMutex);
  if (ready) enterDeepSleep();
  delay(10);
}
