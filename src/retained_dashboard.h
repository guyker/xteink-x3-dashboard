#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Retained {
static const uint32_t MAGIC = 0x58335231;
static const size_t DAYS = 7, HOURS = 24, QUOTES = 4, FEEDS = 3, STORIES = 2;

struct Day {
  char date[11];
  float high, low;
  int32_t code;
};

struct Weather {
  float temperature, feelsLike, high, low, wind, direction, precipitation;
  int32_t humidity, code, utcOffset;
  uint8_t isDay, available, stale;
  char observedAt[17];
  Day days[DAYS];
};

struct Hour {
  char time[17];
  float temperature, wind, rain, code;
  uint8_t flags;
};

struct Hourly {
  Hour hours[HOURS];
  uint8_t count, available, stale;
};

struct Quote {
  float price, change, high, low, history[5];
  int64_t timestamp;
  uint8_t historyMask, available, stale, hasHigh, hasLow;
};

struct Feed {
  char headlines[STORIES][201];
  char summaries[STORIES][321];
  uint8_t count, available, stale;
};

struct Data {
  Weather weather;
  Hourly hourly;
  Quote quotes[QUOTES];
  Feed feeds[FEEDS];
};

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
