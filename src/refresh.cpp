// The background refresh: the dashboard-fetch task fetches every feed into
// refreshData, publishes each step to the loop under dashboardMutex, and
// records the outcome that sets the next wake (schedule.h).
#include "refresh.h"

#include <Arduino.h>
#include <time.h>
#include "app_state.h"
#include "config.h"
#include "data_parse.h"
#include "draw_common.h"
#include "outdoor_activity.h"
#include "pressure_history.h"
#include "sport.h"
#include "surf.h"
#include "trends.h"
#include "weather_fetch.h"

// Consecutive failed refreshes: the step on the retry ladder. Reset on power-up,
// kept across sleep.
RTC_DATA_ATTR static uint8_t fetchFailures = 0;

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

static void publishDashboard(const Dashboard &data) {
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  dashboard = data;
  dashboardGeneration++;
  xSemaphoreGive(dashboardMutex);
}

void markDashboardStale(Dashboard &data) {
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
void recordRefresh(Schedule::Status status, FetchStatus &fetch, int offset) {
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
uint64_t sleepSeconds() {
  const int64_t now = time(nullptr);
  const bool clock = Schedule::clockValid(now);
  if (fetchState.status != Schedule::Status::Ok) {
    if (clock && fetchState.retryAt > 0) return max<int64_t>(10, fetchState.retryAt - now);
    return Schedule::retrySeconds(fetchFailures);
  }
  return clock ? Schedule::secondsToNextUpdate(now, scheduleOffset) : X3_SLEEP_SECONDS;
}

void refreshTask(void *) {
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
