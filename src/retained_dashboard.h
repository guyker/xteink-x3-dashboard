#pragma once
#include <stddef.h>
#include <stdint.h>
#include "calendar_events.h"
#include "insights.h"
#include "outdoor_activity.h"
#include "pressure_history.h"

namespace Retained {
static const uint32_t MAGIC = 0x5833573C;
static const size_t DAYS = 7, HOURS = 24;

struct Sun {
  int64_t rise, set;
  int16_t civil, twilight;
};

struct Day {
  char date[11];
  float high, low;
  int32_t code;
  int8_t rain;
  float sunshine, daylight;  // Seconds.
  Sun sun;
};

struct Weather {
  float temperature, feelsLike, high, low, wind, direction, precipitation, aqi;
  float gust, dewPoint, wetBulb, visibility, uv;
  float pollen[Insights::POLLEN_TYPES];
  int32_t humidity, code;
  uint8_t isDay, available, stale;
  char observedAt[17];
  Day days[DAYS];
};

struct Hour {
  char time[17];
  float temperature, wind, rain, code, gust, dust, precipitation, uv, cloud, cape, aqi;
  uint8_t flags;
};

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