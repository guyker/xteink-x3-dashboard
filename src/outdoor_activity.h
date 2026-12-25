#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace OutdoorActivity {
enum class Status : uint8_t { Unavailable, Go, Layer, Rain, Wind, Heat, Storm };
enum class TemperatureTag : uint8_t { None, Freezing, Cold, Chilly, Warm, Hot, ExtremeHeat };

constexpr float HEAT_C = 36;      // Go later
constexpr float LAYER_C = 15;     // Bring a layer below
constexpr float DUST_TAG_UG_M3 = 50;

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

struct Sample {
  float temperature;
  float wind;
  float rain;
  float code;
};

// Open-Meteo supplies local ISO times. Only use a forecast window with
// consecutive wall-clock hours; an ambiguous or missing hour isn't actionable.
inline int64_t minuteOf(const char *time) {
  if (strlen(time) != 16 || time[4] != '-' || time[7] != '-' ||
      time[10] != 'T' || time[13] != ':') return -1;
  for (int i = 0; i < 16; i++) {
    if (i == 4 || i == 7 || i == 10 || i == 13) continue;
    if (time[i] < '0' || time[i] > '9') return -1;
  }
  auto pair = [&](int i) { return (time[i] - '0') * 10 + time[i + 1] - '0'; };
  const int year = pair(0) * 100 + pair(2), month = pair(5), day = pair(8);
  const int hour = pair(11), minute = pair(14);
  if (year < 1 || month < 1 || month > 12 || hour > 23 || minute > 59) return -1;
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  const int daysInMonth[] = {31, 28 + leap, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (day < 1 || day > daysInMonth[month - 1]) return -1;
  const int priorYears = year - 1;
  int64_t days = 365 * priorYears + priorYears / 4 - priorYears / 100 + priorYears / 400;
  for (int i = 0; i < month - 1; i++) days += daysInMonth[i];
  return (days + day - 1) * 1440 + hour * 60 + minute;
}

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

  bool crossesHour() const { return start % 60 != 0; }

  void add(const char *time, const Sample &sample) {
    if (start < 0) return;
    const int64_t hour = start - start % 60;
    const int64_t offset = minuteOf(time) - hour;
    if (offset != 60 && (offset != 120 || !crossesHour())) return;
    const uint8_t index = offset == 60 ? 0 : 1;
    if (present[index]) ambiguous = true;
    present[index] = true;
    hours[index] = sample;
  }

  int64_t start;
  Sample hours[2] = {};
  bool present[2] = {};
  bool ambiguous = false;
};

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
    const float fraction = (window.start % 60) / 60.0f;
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
