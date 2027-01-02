// The background refresh: the dashboard-fetch task fetches every feed into
// refreshData, publishes each step to the loop under dashboardMutex, and
// records the outcome that sets the next wake (schedule.h).
#include "refresh.h"

#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include "app_state.h"
#include "config.h"
#include "data_parse.h"
#include "draw_common.h"
#include "outdoor_activity.h"
#include "pressure_history.h"
#include "sport.h"
#include "steady_weather.h"
#include "then_here_store.h"
#include "weather_fetch.h"

// Consecutive failed refreshes: the step on the retry ladder. Reset on power-up,
// kept across sleep.
RTC_DATA_ATTR static uint8_t fetchFailures = 0;
// Unix time of the last successful weather fetch; 0 (due) after power-up.
RTC_DATA_ATTR static int64_t weatherFetchedAt = 0;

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

template <typename Visit>
static void visitDigests(Dashboard &data, Visit visit) {
  using Schedule::Feed;
  visit(Feed::Sport, "Sport", X3_SPORT_URL, data.sport, data.feedProblems.sport, Sport::parse);
  visit(Feed::Surf, "Surf", X3_SURF_URL, data.surf, data.feedProblems.surf, Surf::parse);
  visit(Feed::Trends, "Trends", X3_TRENDS_URL, data.trends, data.feedProblems.trends,
        Trends::parse);
  visit(Feed::Prediction, "Prediction", X3_PREDICTION_URL, data.prediction,
        data.feedProblems.prediction, Prediction::parse);
  visit(Feed::Markets, "Markets", X3_MARKETS_URL, data.markets, data.feedProblems.markets,
        Markets::parse);
  visit(Feed::Tech, "Tech", X3_TECH_URL, data.tech, data.feedProblems.tech, Tech::parse);
  visit(Feed::Wsl, "WSL", X3_WSL_URL, data.wsl, data.feedProblems.wsl, Wsl::parse);
}

template <typename Report>
static bool digestHealthy(const Report &report, Sport::Problem problem) {
  return report.available && problem == Sport::Problem::None;
}

// A failed or missing feed is retried on the next wake, never on its own timer.
static bool feedDue(Schedule::Feed feed, int64_t now, int64_t fetchedAt, bool healthy) {
  return forceRefresh || !healthy || Schedule::feedDue(feed, now, fetchedAt, DeviceProfile::ZONE);
}

template <typename Report>
static void refreshDigest(Dashboard &data, const char *name, const char *url, Report &shown,
                          Sport::Problem &problem, bool (*parse)(const char *, Report &),
                          int64_t now) {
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
  report.fetchedAt = Schedule::clockValid(now) ? now : 0;
  shown = report;
  publishDashboard(data);
}

static SteadyWeather::Current currentConditions(const Dashboard &data) {
  const auto &w = data.weather;
  return {DataParse::minuteOf(w.observedAt.c_str()), w.weatherCode, w.isDay, w.temperatureC,
          w.feelsLikeC, w.windSpeedKmh, w.windDirection, w.gustKmh, w.precipitationMm,
          w.uvIndex, static_cast<float>(w.humidity), w.dewPointC, w.wetBulbC, w.visibilityM,
          w.pressureHpa, data.air.aqi};
}

static int64_t steadyWake(const Dashboard &data, const SteadyWeather::Current &previous,
                          bool freshHourly, bool previousCalmAir, int offset,
                          int64_t now, Schedule::WakeSlots slots) {
  if (!Schedule::STEADY_SKIP || !freshHourly || !previousCalmAir ||
      DeviceProfile::ZONE.nextChange(now, slots.following + 1) <= slots.following ||
      !Schedule::canSkipSlot(now, slots, offset, Schedule::MAX_STEADY_SLEEP_S) ||
      !Schedule::weatherOnlyAt(slots.next, offset) ||
      !OutdoorActivity::hasCoveredHour(data.outdoor) || data.outdoor.snowOrFog ||
      data.outdoor.status == OutdoorActivity::Status::Rain ||
      data.outdoor.status == OutdoorActivity::Status::Storm ||
      data.outdoor.status == OutdoorActivity::Status::Heat ||
      data.outdoor.status == OutdoorActivity::Status::Wind ||
      !data.outdoor.dustKnown || data.outdoor.dusty ||
      !(Pressure::change(data.pressure) > -Insights::PRESSURE_FALL_HPA) ||
      (DeviceProfile::CALENDAR &&
       strncmp(data.events.fetchedFor, data.weather.observedAt.c_str(), 10) != 0)) return 0;
  for (uint8_t i = 0; i < Insights::POLLEN_TYPES; i++)
    if (data.air.pollen[i] >= Insights::POLLEN_LIMITS[i]) return 0;

  const auto current = currentConditions(data);
  static const int64_t epochMinute = DataParse::minuteOf("1970-01-01T00:00");
  const int64_t localNow = epochMinute + now / 60 + offset;
  const int64_t until = epochMinute + (slots.following + 59) / 60 + offset;
  if (current.minute > localNow || localNow - current.minute > 30 ||
      current.minute / 1440 != localNow / 1440 ||
      !SteadyWeather::stableNow(previous, current)) return 0;
  const auto *sun = Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS, localNow);
  if (!sun || (current.minute <= sun->rise && sun->rise <= until) ||
      (current.minute <= sun->set && sun->set <= until)) return 0;
  if (!SteadyWeather::stableThrough(current, until, data.hourly.count, [&](uint8_t i) {
    const auto &h = data.hourly.hours[i];
    return SteadyWeather::Hour{DataParse::minuteOf(h.time.c_str()), h.hasCode ? h.code : NAN,
        h.hasTemperature ? h.temperature : NAN, h.hasWind ? h.wind : NAN,
        h.gust, h.hasRain ? h.rain : NAN, h.precipitation, h.uv, h.cloud, h.cape, h.dust, h.aqi};
  })) return 0;
  return slots.following;
}

// Fetches the dashboards due on this wake (all on boot or a Power refresh).
// Returns NoNetwork without Wi-Fi and NoData when due weather could not be
// fetched; digests failing alone still count as a successful refresh. The
// previous outlook (and its warnings) stays on screen until this refresh
// replaces it; it becomes unavailable only if the weather or hourly fetch fails.
static Schedule::Status refreshDashboard(Dashboard &data, Diary::Session &session) {
  using Schedule::Feed;
  data.steadyWakeAt = 0;
  const int64_t started = time(nullptr);
  const bool weatherHealthy = data.fetch.status == Schedule::Status::Ok &&
      data.weather.available && !data.weather.stale && data.hourly.available &&
      !data.hourly.stale;
  const bool weatherDue =
      feedDue(Feed::Weather, started, weatherFetchedAt, weatherHealthy);
  bool due[Schedule::FEEDS] = {weatherDue};
  bool anyDue = weatherDue;
  visitDigests(data, [&](Feed feed, auto, auto, const auto &report, auto problem, auto) {
    due[static_cast<size_t>(feed)] =
        feedDue(feed, started, report.fetchedAt, digestHealthy(report, problem));
    anyDue |= due[static_cast<size_t>(feed)];
  });
  if (!anyDue) {
    Serial.println("Refresh: nothing due on this wake.");
    return Schedule::Status::Ok;
  }
  Serial.printf("Refresh: due weather %u, sport %u, surf %u, trends %u, prediction %u, "
                "markets %u, tech %u, wsl %u.\n", due[0], due[1], due[2], due[3], due[4], due[5],
                due[6], due[7]);

  const bool previousCalmAir = data.weather.available && !data.weather.stale &&
                              data.outdoor.dustKnown && !data.outdoor.dusty;
  const auto previous = currentConditions(data);
  if (weatherDue) {
    markDashboardStale(data);
    publishDashboard(data);
  }
  session.wifiAttempted = true;
  session.wifiOk = connectNetwork();
  if (!session.wifiOk) {
    if (weatherDue) data.outdoor = {};
    visitDigests(data, [&](Feed feed, auto, auto, auto &, auto &problem, auto) {
      if (due[static_cast<size_t>(feed)]) problem = Sport::Problem::NoNetwork;
    });
    return Schedule::Status::NoNetwork;
  }
  const int32_t rssi = WiFi.RSSI();
  session.rssi = static_cast<int8_t>(constrain(rssi, -127, 0));
  bool freshWeather = false, freshHourly = false;
  if (weatherDue) {
    session.attempted |= 1;
    freshWeather = fetchWeather(data.weather);
    if (freshWeather) {
      const int64_t fetchedAt = time(nullptr);
      if (Schedule::clockValid(fetchedAt)) {
        char local[17];
        Sport::localTimestamp(fetchedAt, DeviceProfile::ZONE.offset(fetchedAt), local, sizeof(local));
        data.weather.fetchedAt = local;
        weatherFetchedAt = fetchedAt;
      }
      data.air = {};  // Must match the new weather time; refetched below.
      Pressure::record(data.pressure,
                       DataParse::minuteOf(data.weather.observedAt.substring(0, 16).c_str()),
                       data.weather.pressureHpa);
    }
    freshHourly = fetchHourly(data.hourly);
    if (freshWeather && freshHourly) session.succeeded |= 1;
    data.outdoor = freshWeather && freshHourly ? outdoorOutlook(data) : OutdoorActivity::Outlook{};
    if (freshWeather && freshHourly && !OutdoorActivity::hasCoveredHour(data.outdoor))
      Serial.printf("Outside: incomplete next-hour readings at %s.\n",
                    data.weather.observedAt.c_str());
    publishDashboard(data);
    if (freshWeather || freshHourly) {
      const String weatherTime = freshWeather ? data.weather.observedAt : String();
      AirReport freshAir;
      data.outdoor.dustKnown = fetchAir(freshHourly ? &data.hourly : nullptr, weatherTime,
                                       data.outdoor.dusty, freshAir);
      if (freshWeather) data.air = freshAir;
      publishDashboard(data);
    }
    if (freshWeather && DeviceProfile::CALENDAR) {
      fetchEvents(data.weather, data.events);
      publishDashboard(data);
    }
  }
  const int64_t digestTime = time(nullptr);
  visitDigests(data, [&](Feed feed, auto name, auto url, auto &report, auto &problem, auto parse) {
    if (due[static_cast<size_t>(feed)]) {
      const uint16_t bit = 1U << static_cast<unsigned>(feed);
      session.attempted |= bit;
      refreshDigest(data, name, url, report, problem, parse, digestTime);
      if (problem == Sport::Problem::None) session.succeeded |= bit;
    }
  });
  const int64_t newspaperTime = time(nullptr);
  if (Schedule::clockValid(newspaperTime) &&
      ThenHere::needsRefresh(data.thenHere, newspaperTime, due[static_cast<size_t>(Feed::Sport)])) {
    constexpr uint16_t newspaper = 1U << Schedule::FEEDS;
    session.attempted |= newspaper;
    if (ThenHereStore::refresh(data.thenHere)) session.succeeded |= newspaper;
    else ThenHereStore::loadPhoto(data.thenHere);
  } else {
    ThenHereStore::loadPhoto(data.thenHere);  // No-op unless the photo was lost in sleep.
  }
  if (freshWeather) {
    const int64_t now = time(nullptr);
    bool digestsHealthy = true;
    visitDigests(data, [&](Feed, auto, auto, const auto &report, auto problem, auto) {
      digestsHealthy &= digestHealthy(report, problem);
    });
    const auto slots = Schedule::wakeSlots(now, DeviceProfile::ZONE);
    if (digestsHealthy)
      data.steadyWakeAt =
          steadyWake(data, previous, freshHourly, previousCalmAir,
                     DeviceProfile::ZONE.offset(now), now, slots);
    if (data.steadyWakeAt)
      Serial.printf("Schedule: steady weather; skipping one timer slot, next wake in %u s.\n",
                    static_cast<unsigned>(data.steadyWakeAt - now));
  }
  if (!weatherDue) return Schedule::Status::Ok;
  return freshWeather ? Schedule::Status::Ok : Schedule::Status::NoData;
}

// Records a refresh outcome: success clears the failures; each failure moves
// one step along the retry ladder.
void recordRefresh(Schedule::Status status, FetchStatus &fetch) {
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
  // No retries in a quiet period: wait for the first slot after it.
  if (Schedule::quietAt(fetch.retryAt, DeviceProfile::ZONE)) {
    fetch.retryAt = Schedule::nextWake(fetch.retryAt, DeviceProfile::ZONE);
    fetch.retryIn = static_cast<uint32_t>(fetch.retryAt - now);
  }
}

// Seconds to sleep: until the retry after a failure, else until the next slot
// of any dashboard; the configured fallback while the clock has never been set.
// `refreshed`: this wake fetched, so a slot just ahead is skipped.
uint64_t sleepSeconds(bool refreshed, int64_t steadyWakeAt) {
  const int64_t now = time(nullptr);
  const bool clock = Schedule::clockValid(now);
  if (fetchState.status != Schedule::Status::Ok) {
    if (clock && fetchState.retryAt > 0) return max<int64_t>(10, fetchState.retryAt - now);
    return Schedule::retrySeconds(fetchFailures);
  }
  if (!clock) return Schedule::UNSYNCED_SLEEP_S;
  if (Schedule::keepPlannedWake(now, steadyWakeAt))
    return max<int64_t>(1, steadyWakeAt - now);
  const int64_t gap = refreshed ? Schedule::MIN_GAP_S : Schedule::NO_REFRESH_GAP_S;
  return max<int64_t>(1, Schedule::nextWake(now + gap, DeviceProfile::ZONE) - now);
}

void refreshTask(void *) {
  Diary::Session session;
  const Schedule::Status status = refreshDashboard(refreshData, session);
  recordRefresh(status, refreshData.fetch);
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  fetchState = refreshData.fetch;
  diarySession = session;
  dashboard = refreshData;
  dashboardGeneration++;
  xSemaphoreGive(dashboardMutex);
  Serial.printf("Refresh status %u; failures %u; clock %lld; next attempt in %u s.\n",
                static_cast<unsigned>(status), fetchFailures,
                static_cast<long long>(time(nullptr)),
                static_cast<unsigned>(sleepSeconds(true, refreshData.steadyWakeAt)));
  Serial.printf("Refresh complete: free heap %u, minimum heap %u, "
                "worker stack free %u bytes.\n",
                ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                uxTaskGetStackHighWaterMark(nullptr));
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  refreshComplete = true;
  xSemaphoreGive(dashboardMutex);
  vTaskDelete(nullptr);
}
