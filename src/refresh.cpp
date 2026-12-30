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

// Fetches one digest dashboard. They refresh only on the
// weather's wakes, so the refresh periods apply to all of them. A digest is
// fetched on the wake that brings its age closest to an hour (Sport::due); a
// boot or Power refresh fetches it regardless of its age. A failure keeps the
// previous digest, is retried on the next wake and never changes the weather's
// retry ladder.
template <typename Report>
static void refreshDigest(Dashboard &data, const char *name, const char *url, Report &shown,
                          Sport::Problem &problem, bool (*parse)(const char *, Report &)) {
  const int64_t now = time(nullptr);
  const bool clock = Schedule::clockValid(now);
  if (!forceRefresh && clock &&
      !Sport::due(now, shown.fetchedAt,
                  Schedule::secondsToNextUpdate(now, scheduleOffset))) return;
  String body;
  Report report;
  int status;
  const bool fetched = fetchUrl(url, body, false, &status);
  const bool parsed = fetched && parse(body.c_str(), report);
  problem = Sport::problemFor(true, fetched ? 200 : (status == 200 ? -1 : status), parsed);
  if (!parsed) {
    Serial.printf("%s: digest unavailable; keeping the previous one.\n", name);
    publishDashboard(data);
    return;
  }
  report.fetchedAt = clock ? now : 0;
  shown = report;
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
                         Sport::Problem::NoNetwork, Sport::Problem::NoNetwork,
                         Sport::Problem::NoNetwork, Sport::Problem::NoNetwork};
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
  refreshDigest(data, "Sport", X3_SPORT_URL, data.sport, data.feedProblems.sport, Sport::parse);
  refreshDigest(data, "Surf", X3_SURF_URL, data.surf, data.feedProblems.surf, Surf::parse);
  refreshDigest(data, "Trends", X3_TRENDS_URL, data.trends, data.feedProblems.trends,
                Trends::parse);
  refreshDigest(data, "Prediction", X3_PREDICTION_URL, data.prediction,
                data.feedProblems.prediction, Prediction::parse);
  refreshDigest(data, "Markets", X3_MARKETS_URL, data.markets, data.feedProblems.markets,
                Markets::parse);
  refreshDigest(data, "Tech", X3_TECH_URL, data.tech, data.feedProblems.tech, Tech::parse);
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
// `refreshed`: this wake fetched, so an update minute just ahead is skipped.
uint64_t sleepSeconds(bool refreshed) {
  const int64_t now = time(nullptr);
  const bool clock = Schedule::clockValid(now);
  if (fetchState.status != Schedule::Status::Ok) {
    if (clock && fetchState.retryAt > 0) return max<int64_t>(10, fetchState.retryAt - now);
    return Schedule::retrySeconds(fetchFailures);
  }
  if (!clock) return X3_SLEEP_SECONDS;
  return Schedule::secondsToNextUpdate(now, scheduleOffset, Schedule::PERIODS,
                                       Schedule::PERIOD_COUNT,
                                       refreshed ? Schedule::MIN_GAP_S :
                                                   Schedule::NO_REFRESH_GAP_S);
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
                static_cast<long long>(time(nullptr)), static_cast<unsigned>(sleepSeconds(true)));
  Serial.printf("Refresh complete: free heap %u, minimum heap %u, "
                "worker stack free %u bytes.\n",
                ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                uxTaskGetStackHighWaterMark(nullptr));
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  refreshComplete = true;
  xSemaphoreGive(dashboardMutex);
  vTaskDelete(nullptr);
}
