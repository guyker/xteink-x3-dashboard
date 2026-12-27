#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "data_parse.h"

namespace OutdoorActivity {
enum class Status : uint8_t { Unavailable, Go, Layer, Rain, Wind, Heat, Storm };
enum class TemperatureTag : uint8_t { None, Freezing, Cold, Chilly, Warm, Hot, ExtremeHeat };

constexpr float HEAT_C = 36;      // Go later
constexpr float LAYER_C = 15;     // Bring a layer below
constexpr float DUST_TAG_UG_M3 = 50;
constexpr int HOUR_MINUTES = 60;

struct Outlook {
  Status status = Status::Unavailable;
  TemperatureTag temperatureTag = TemperatureTag::None;
  bool dustKnown = false;
  bool dusty = false;
  float rainChance = 0;
  float peakWind = 0;
  bool wetNow = false;
  bool snowOrFog = false;
};

inline bool hasCoveredHour(const Outlook &outlook) {
  return outlook.status != Status::Unavailable || outlook.snowOrFog;
}

struct Sample {
  float temperature;
  float wind;
  float rain;
  float code;
};

using DataParse::minuteOf;

inline TemperatureTag temperatureTag(float feelsLike) {
  if (!isfinite(feelsLike)) return TemperatureTag::None;
  if (feelsLike <= 0) return TemperatureTag::Freezing;
  if (feelsLike < 10) return TemperatureTag::Cold;
  if (feelsLike <= 17) return TemperatureTag::Chilly;
  if (feelsLike >= 40) return TemperatureTag::ExtremeHeat;
  if (feelsLike >= 32) return TemperatureTag::Hot;
  if (feelsLike >= 26) return TemperatureTag::Warm;
  return TemperatureTag::None;
}

// True when the outlook headline already says what the tag would: "Bring a
// layer" for cold tags, "Go later" for warm and hot ones.
inline bool tagRepeatsStatus(Status status, TemperatureTag tag) {
  switch (tag) {
    case TemperatureTag::Freezing: case TemperatureTag::Cold: case TemperatureTag::Chilly:
      return status == Status::Layer;
    case TemperatureTag::Warm: case TemperatureTag::Hot: case TemperatureTag::ExtremeHeat:
      return status == Status::Heat;
    case TemperatureTag::None: return false;
  }
  return false;
}

inline bool dustIsCurrent(const char *weatherTime, const char *dustTime, float dust) {
  const int64_t weather = minuteOf(weatherTime), measured = minuteOf(dustTime);
  if (weather < 0 || measured < 0 || !isfinite(dust) || dust < 0) return false;
  const int64_t delta = weather - measured;
  return delta >= 0 && delta < 60;
}

inline bool dustyAt(const char *weatherTime, const char *dustTime, float dust) {
  return dustIsCurrent(weatherTime, dustTime, dust) && dust >= DUST_TAG_UG_M3;
}

struct Window {
  explicit Window(const char *time) : start(minuteOf(time)) {}

  bool crossesHour() const { return start % HOUR_MINUTES != 0; }

  // Hourly buckets are timestamped at their end, including the partial bucket
  // when the window begins between two whole hours.
  int bucketIndex(int64_t minute) const {
    if (start < 0) return -1;
    const int64_t offset = minute - (start - start % HOUR_MINUTES);
    if (offset == HOUR_MINUTES) return 0;
    if (offset == 2 * HOUR_MINUTES && crossesHour()) return 1;
    return -1;
  }

  void add(const char *time, const Sample &sample) {
    const int index = bucketIndex(minuteOf(time));
    if (index < 0) return;
    if (present[index]) ambiguous = true;
    present[index] = true;
    hours[index] = sample;
  }

  int64_t start;
  Sample hours[2] = {};
  bool present[2] = {};
  bool ambiguous = false;
};

inline void windowText(int64_t start, char (&out)[12]) {
  out[0] = '\0';
  if (start < 0) return;
  const unsigned hour = start / HOUR_MINUTES % 24, minute = start % HOUR_MINUTES;
  snprintf(out, sizeof(out), "%02u:%02u-%02u:%02u", hour, minute, (hour + 1) % 24, minute);
}

inline bool storm(float code) { return code == 95 || code == 96 || code == 99; }

inline bool wet(float code) {
  return (code >= 51 && code <= 67) || (code >= 80 && code <= 82);
}

inline bool snowOrFog(float code) {
  return code == 45 || code == 48 || (code >= 71 && code <= 77) ||
      code == 85 || code == 86;
}

inline bool knownCode(float code) {
  switch (isfinite(code) && code >= 0 && code <= 99 && truncf(code) == code ?
          static_cast<int>(code) : -1) {
    case 0: case 1: case 2: case 3:
    case 45: case 48:
    case 51: case 53: case 55: case 56: case 57:
    case 61: case 63: case 65: case 66: case 67:
    case 71: case 73: case 75: case 77:
    case 80: case 81: case 82: case 85: case 86:
    case 95: case 96: case 99: return true;
    default: return false;
  }
}

inline bool valid(const Sample &sample) {
  return isfinite(sample.temperature) && isfinite(sample.wind) && sample.wind >= 0 &&
      sample.rain >= 0 && sample.rain <= 100 && knownCode(sample.code);
}

inline Outlook assess(const Window &window, float airTemperature, float feelsLike, float wind,
                      float precipitation, int code) {
  Outlook result;
  if (window.start < 0 || window.ambiguous || !window.present[0] ||
      !isfinite(airTemperature) || !isfinite(feelsLike) || !isfinite(wind) || wind < 0 ||
      !isfinite(precipitation) || precipitation < 0 || !knownCode(code)) return result;

  const Sample &next = window.hours[0];
  if (!valid(next)) return result;
  float endTemperature = next.temperature, endWind = next.wind;
  bool stormAhead = storm(next.code), wetAhead = wet(next.code);
  bool snowOrFogAhead = snowOrFog(next.code);
  result.rainChance = next.rain;
  if (window.crossesHour()) {
    const Sample &following = window.hours[1];
    if (!window.present[1] || !valid(following)) return {};
    const float fraction = (window.start % HOUR_MINUTES) / static_cast<float>(HOUR_MINUTES);
    endTemperature += (following.temperature - next.temperature) * fraction;
    endWind += (following.wind - next.wind) * fraction;
    // The probability belongs to the hour ending at each timestamp.
    result.rainChance = fmaxf(result.rainChance, following.rain);
    stormAhead |= storm(following.code);
    wetAhead |= wet(following.code);
    snowOrFogAhead |= snowOrFog(following.code);
  }

  result.peakWind = fmaxf(wind, fmaxf(next.wind, endWind));
  result.wetNow = precipitation >= 0.1f || wet(code);
  result.snowOrFog = snowOrFog(code) || snowOrFogAhead;
  const float hottest = fmaxf(feelsLike, fmaxf(next.temperature, endTemperature));
  const float coldest = fminf(feelsLike, fminf(next.temperature, endTemperature));
  if (storm(code) || stormAhead) result.status = Status::Storm;
  else if (result.snowOrFog) return result;
  else if (hottest >= HEAT_C) result.status = Status::Heat;
  else if (result.wetNow || wetAhead || result.rainChance >= 60)
    result.status = Status::Rain;
  else if (result.peakWind >= 30) result.status = Status::Wind;
  else if (coldest < LAYER_C) result.status = Status::Layer;
  else result.status = Status::Go;

  result.temperatureTag = temperatureTag(feelsLike);
  return result;
}
}
