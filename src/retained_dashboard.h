#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "calendar_events.h"
#include "data_parse.h"
#include "insights.h"
#include "outdoor_activity.h"
#include "pressure_history.h"

namespace Retained {
static const uint32_t MAGIC = 0x5833573E;
static const size_t DAYS = 7, HOURS = 24;

struct Sun {
  int64_t rise, set;
  int16_t civil, twilight;
};

struct Day {
  Sun sun;
  float high, low;
  int32_t code;
  float sunshine, daylight;  // Seconds.
  char date[11];
  int8_t rain;
};

struct Weather {
  float temperature, feelsLike, high, low, wind, direction, precipitation, aqi;
  Insights::AqiDetail aqiDetail;
  float gust, dewPoint, wetBulb, visibility, uv;
  float pollen[Insights::POLLEN_TYPES];
  int32_t humidity, code;
  uint8_t isDay, available, stale;
  char observedAt[17];
  Day days[DAYS];
};

struct HourTime {
  uint8_t pairs[6];  // YYYY-MM-DDThh:mm as six digit pairs.
};

inline HourTime encodeHourTime(const char *time) {
  if (DataParse::minuteOf(time) < 0) return {};
  constexpr int offsets[] = {0, 2, 5, 8, 11, 14};
  HourTime result = {};
  for (size_t i = 0; i < 6; i++) {
    const char *pair = time + offsets[i];
    result.pairs[i] = (pair[0] - '0') * 10 + pair[1] - '0';
  }
  return result;
}

inline bool decodeHourTime(const HourTime &time, char (&out)[17]) {
  const auto &p = time.pairs;
  for (uint8_t pair : p)
    if (pair > 99) return false;
  if (!(p[0] || p[1] || p[2] || p[3] || p[4] || p[5])) {
    out[0] = '\0';
    return true;
  }
  snprintf(out, sizeof(out), "%02u%02u-%02u-%02uT%02u:%02u",
           p[0], p[1], p[2], p[3], p[4], p[5]);
  return DataParse::minuteOf(out) >= 0;
}

struct Hour {
  float temperature, wind, rain, code, gust, dust, precipitation, uv, cloud, cape, aqi;
  HourTime time;
  uint8_t flags;
};
static_assert(sizeof(Hour) == 52, "Retained hourly forecasts must fit the RTC budget");

struct Hourly {
  Hour hours[HOURS];
  uint8_t count, available, stale;
};

struct Data {
  Weather weather;
  Hourly hourly;
  Pressure::History pressure;
  Calendar::Events events;
  // The latest refresh's next-hour outlook, so warnings survive sleep.
  OutdoorActivity::Outlook outdoor;
};

// Rejects enum values a corrupted snapshot could hold.
inline bool outlookValid(const OutdoorActivity::Outlook &outlook) {
  return static_cast<uint8_t>(outlook.status) <= static_cast<uint8_t>(OutdoorActivity::Status::Storm) &&
         static_cast<uint8_t>(outlook.temperatureTag) <=
             static_cast<uint8_t>(OutdoorActivity::TemperatureTag::ExtremeHeat);
}

struct Snapshot {
  uint32_t magic, checksum;
  Data data;
};

static_assert(sizeof(Snapshot) <= 6144, "RTC cache exceeds its memory budget");

inline uint32_t checksum(const Data &data) {
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&data);
  uint32_t result = 2166136261U;
  for (size_t i = 0; i < sizeof(data); i++) {
    result ^= bytes[i];
    result *= 16777619U;
  }
  return result;
}

inline bool valid(const Snapshot &snapshot) {
  return snapshot.magic == MAGIC && snapshot.checksum == checksum(snapshot.data);
}
}