#pragma once

#include <math.h>
#include <stdint.h>

namespace WeatherCodes {
enum class Family : uint8_t {
  Clear, MainlyClear, PartlyCloudy, Overcast, Fog, Drizzle, Rain, RainShowers,
  Snow, SnowGrains, SnowShowers, Thunderstorm
};
enum class Severity : uint8_t { Light, Moderate, Heavy };
enum class Hail : uint8_t { None, Light, Heavy };

struct Condition {
  uint8_t code;
  const char *description;
  Family family;
  Severity severity;
  bool freezing;
  Hail hail;
};

#include "weather_codes_generated.h"

inline const Condition *lookup(float code) {
  if (!isfinite(code) || code < 0 || code > UINT8_MAX || truncf(code) != code) return nullptr;
  for (const auto &condition : CONDITIONS)
    if (condition.code == static_cast<uint8_t>(code)) return &condition;
  return nullptr;
}

inline const char *description(float code) {
  const auto *condition = lookup(code);
  return condition ? condition->description : "Unknown";
}

inline bool isRain(Family family) {
  return family == Family::Rain || family == Family::RainShowers;
}

inline bool isSnow(Family family) {
  return family == Family::Snow || family == Family::SnowGrains || family == Family::SnowShowers;
}
}
