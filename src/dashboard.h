// Data shown by the dashboards. The refresh worker fills one copy and the
// loop draws another; see app_state.h for who owns which.
#pragma once

#include <Arduino.h>
#include <math.h>
#include "battery.h"
#include "calendar_events.h"
#include "insights.h"
#include "markets.h"
#include "outdoor_activity.h"
#include "prediction.h"
#include "pressure_history.h"
#include "schedule.h"
#include "sport.h"
#include "surf.h"
#include "tech.h"
#include "then_here.h"
#include "timeline.h"
#include "trends.h"
#include "wsl.h"

static const uint8_t FORECAST_DAYS = 7;
static const uint8_t DISPLAYED_DAYS = 2;  // Day cards after today.
static const uint8_t FORECAST_HOURS = 32;  // Fetched and retained; the Next 32 hours screen.
static const uint8_t WEATHER_HOURS = 24;   // The Weather and Outside screens' window.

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
  float feels = NAN;          // Apparent temperature, C.
  float humidity = NAN;       // Relative, %.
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
  // Hours within the Weather and Outside screens' 24-hour window.
  uint8_t dayCount() const { return count < WEATHER_HOURS ? count : WEATHER_HOURS; }
};

// Current air quality; values are NAN unless valid for the weather time.
struct AirReport {
  float aqi = NAN;  // US AQI.
  Insights::AqiDetail aqiDetail;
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
  Sport::Problem prediction = Sport::Problem::NotTried;
  Sport::Problem markets = Sport::Problem::NotTried;
  Sport::Problem tech = Sport::Problem::NotTried;
  Sport::Problem wsl = Sport::Problem::NotTried;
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
  int64_t steadyWakeAt = 0;            // Absolute replacement for one skipped weather wake.
  Sport::Report sport = {};           // ATP digest, fetched about hourly.
  Surf::Report surf = {};             // Surf digest, fetched about hourly.
  Trends::Report trends = {};         // Google and Bluesky digest, fetched about hourly.
  Prediction::Report prediction = {};
  Markets::Report markets = {};
  Tech::Report tech = {};
  Wsl::Report wsl = {};
  ThenHere::Report thenHere = {};
  FeedProblems feedProblems;
};
