#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "calendar_events.h"
#include "data_parse.h"
#include "insights.h"
#include "outdoor_activity.h"
#include "pressure_history.h"

namespace Retained {
static const uint32_t MAGIC = 0x58335743;
static const size_t DAYS = 7, HOURS = 32;

// Forecast numbers are kept as whole multiples of their source precision
// (Open-Meteo sends at most 1 or 2 decimals), so they come back unchanged.
// Larger values than a field can hold are clamped; MISSING stands for NAN.
constexpr uint16_t MISSING = 0xFFFF;
constexpr int16_t MISSING_SIGNED = INT16_MIN;

inline uint16_t packUnsigned(float value, float scale) {
  if (!isfinite(value) || value < 0) return MISSING;
  const float scaled = roundf(value * scale);
  return scaled >= MISSING ? MISSING - 1 : static_cast<uint16_t>(scaled);
}

inline float unpackUnsigned(uint16_t value, float scale) {
  return value == MISSING ? NAN : value / scale;
}

inline int16_t packSigned(float value, float scale) {
  if (!isfinite(value)) return MISSING_SIGNED;
  const float scaled = roundf(value * scale);
  return scaled <= MISSING_SIGNED ? MISSING_SIGNED + 1 :
         scaled > INT16_MAX ? INT16_MAX : static_cast<int16_t>(scaled);
}

inline float unpackSigned(int16_t value, float scale) {
  return value == MISSING_SIGNED ? NAN : value / scale;
}

// Local minutes since 1970 (DataParse::minuteOf) fit 32 bits.
struct Sun {
  int32_t rise, set;
  int16_t civil, twilight;
};

struct DayDate {
  uint8_t pairs[4];  // YYYY-MM-DD as four digit pairs; all zero if empty.
};

inline DayDate encodeDayDate(const char *date) {
  DayDate result = {};
  if (strlen(date) != 10 || date[4] != '-' || date[7] != '-') return result;
  constexpr int offsets[] = {0, 2, 5, 8};
  for (size_t i = 0; i < 4; i++) {
    const char *pair = date + offsets[i];
    if (pair[0] < '0' || pair[0] > '9' || pair[1] < '0' || pair[1] > '9') return {};
    result.pairs[i] = (pair[0] - '0') * 10 + pair[1] - '0';
  }
  return result;
}

inline bool decodeDayDate(const DayDate &date, char (&out)[11]) {
  const auto &p = date.pairs;
  for (uint8_t pair : p)
    if (pair > 99) return false;
  if (!(p[0] || p[1] || p[2] || p[3])) {
    out[0] = '\0';
    return true;
  }
  if (p[2] < 1 || p[2] > 12 || p[3] < 1 || p[3] > 31) return false;
  snprintf(out, sizeof(out), "%02u%02u-%02u-%02u", p[0], p[1], p[2], p[3]);
  return true;
}

struct Day {
  Sun sun;
  float sunshine, daylight;  // Seconds.
  int16_t high, low;         // Tenths of a degree.
  DayDate date;
  uint8_t code;
  int8_t rain;
};

// A forecast day's numbers as the dashboard holds them; NAN round-trips.
struct DayValues {
  float high, low, sunshine, daylight;
  int code, rain;
  int64_t rise, set;
  int16_t civil, twilight;
};

inline void packDay(const DayValues &v, Day &day) {
  day.high = packSigned(v.high, 10);
  day.low = packSigned(v.low, 10);
  day.code = v.code >= 0 && v.code < 0xFF ? static_cast<uint8_t>(v.code) : 0;
  day.rain = static_cast<int8_t>(v.rain);
  day.sunshine = v.sunshine;
  day.daylight = v.daylight;
  const bool fits = v.rise >= INT32_MIN && v.rise <= INT32_MAX &&
                    v.set >= INT32_MIN && v.set <= INT32_MAX;
  day.sun = fits ? Sun{static_cast<int32_t>(v.rise), static_cast<int32_t>(v.set), v.civil,
                       v.twilight} :
                   Sun{-1, -1, 0, 0};
}

inline DayValues unpackDay(const Day &day) {
  return {unpackSigned(day.high, 10), unpackSigned(day.low, 10), day.sunshine, day.daylight,
          day.code, day.rain, day.sun.rise, day.sun.set, day.sun.civil, day.sun.twilight};
}

struct Weather {
  float temperature, feelsLike, high, low, wind, direction, precipitation, aqi;
  Insights::AqiDetail aqiDetail;
  float gust, dewPoint, wetBulb, visibility, uv, pressure;
  float pollen[Insights::POLLEN_TYPES];
  int32_t humidity, code;
  uint8_t isDay, available, stale;
  char observedAt[17];
  Day days[DAYS];
};

struct HourTime {
  uint8_t century, year, dateHourHigh, dateHourLow, minute;
};

inline HourTime encodeHourTime(const char *time) {
  if (DataParse::minuteOf(time) < 0) return {};
  const auto pair = [time](unsigned i) -> uint8_t {
    return (time[i] - '0') * 10 + time[i + 1] - '0';
  };
  // Keep the original date precision and range while saving two bytes per Hour.
  const unsigned packed = (pair(5) << 10) | (pair(8) << 5) | pair(11);
  return {pair(0), pair(2), static_cast<uint8_t>(packed >> 8),
          static_cast<uint8_t>(packed), pair(14)};
}

inline bool decodeHourTime(const HourTime &time, char (&out)[17]) {
  const unsigned packed = (time.dateHourHigh << 8) | time.dateHourLow;
  if (!(time.century || time.year || packed || time.minute)) {
    out[0] = '\0';
    return true;
  }
  const unsigned month = packed >> 10, day = (packed >> 5) & 31, hour = packed & 31;
  if (time.century > 99 || time.year > 99 || month < 1 || month > 12 ||
      day < 1 || hour > 23 || time.minute > 59) return false;
  snprintf(out, sizeof(out), "%02u%02u-%02u-%02uT%02u:%02u",
           time.century, time.year, month, day, hour, time.minute);
  return DataParse::minuteOf(out) >= 0;
}

// Scales: tenths for temperature, feels-like, wind, gusts, dust and CAPE;
// hundredths for rain amount and UV; whole AQI. Rain chance, code, cloud and
// humidity are 0-100 or 255.
struct Hour {
  int16_t temperature, feels;
  uint16_t wind, gust, dust, precipitation, uv, cape, aqi;
  uint8_t rain, code, cloud, humidity;
  uint8_t flags;
  HourTime time;
};
static_assert(sizeof(Hour) == 28, "Retained hourly forecasts must fit the RTC budget");
constexpr uint8_t MISSING_BYTE = 0xFF;

// An hour's numbers as the dashboard holds them; NAN round-trips. Rain chance
// and cloud are 0-100, codes below 255; other values come back as NAN.
struct HourValues {
  float temperature, wind, rain, code, gust, dust, precipitation, uv, cloud, cape, aqi, feels,
      humidity;
};

inline uint8_t packByte(float value, float max) {
  return value >= 0 && value <= max ? static_cast<uint8_t>(lroundf(value)) : MISSING_BYTE;
}

inline float unpackByte(uint8_t value) {
  return value == MISSING_BYTE ? NAN : static_cast<float>(value);
}

inline void packHour(const HourValues &v, Hour &hour) {
  hour.temperature = packSigned(v.temperature, 10);
  hour.wind = packUnsigned(v.wind, 10);
  hour.rain = packByte(v.rain, 100);
  hour.code = packByte(v.code, MISSING_BYTE - 1);
  hour.gust = packUnsigned(v.gust, 10);
  hour.dust = packUnsigned(v.dust, 10);
  hour.precipitation = packUnsigned(v.precipitation, 100);
  hour.uv = packUnsigned(v.uv, 100);
  hour.cloud = packByte(v.cloud, 100);
  hour.cape = packUnsigned(v.cape, 10);
  hour.aqi = packUnsigned(v.aqi, 1);
  hour.feels = packSigned(v.feels, 10);
  hour.humidity = packByte(v.humidity, 100);
}

inline HourValues unpackHour(const Hour &hour) {
  return {unpackSigned(hour.temperature, 10), unpackUnsigned(hour.wind, 10),
          unpackByte(hour.rain), unpackByte(hour.code), unpackUnsigned(hour.gust, 10),
          unpackUnsigned(hour.dust, 10), unpackUnsigned(hour.precipitation, 100),
          unpackUnsigned(hour.uv, 100), unpackByte(hour.cloud), unpackUnsigned(hour.cape, 10),
          unpackUnsigned(hour.aqi, 1), unpackSigned(hour.feels, 10), unpackByte(hour.humidity)};
}

struct Hourly {
  Hour hours[HOURS];
  uint8_t count, available, stale;
};

// Pressure::History in tenths of a hPa; zero still means no reading.
struct PressureHistory {
  int32_t lastHour;
  uint16_t hPa[Pressure::HOURS];
};

inline PressureHistory packPressure(const Pressure::History &history) {
  PressureHistory result = {};
  result.lastHour = history.lastHour < INT32_MIN ? INT32_MIN :
                    history.lastHour > INT32_MAX ? INT32_MAX :
                                                   static_cast<int32_t>(history.lastHour);
  for (uint8_t i = 0; i < Pressure::HOURS; i++)
    result.hPa[i] = Pressure::plausible(history.hPa[i]) ? packUnsigned(history.hPa[i], 10) : 0;
  return result;
}

inline Pressure::History unpackPressure(const PressureHistory &history) {
  Pressure::History result = {};
  result.lastHour = history.lastHour;
  for (uint8_t i = 0; i < Pressure::HOURS; i++)
    result.hPa[i] = history.hPa[i] == 0 || history.hPa[i] == MISSING ? 0 : history.hPa[i] / 10.0f;
  return result;
}

// Calendar::Events with each date stored as a day offset from the fetch date
// and the text packed into one pool: the Hebrew dates, then each event's title
// and Hebrew text, NUL-terminated. Three years of Hebcal data needed at most
// 215 bytes for three days; events that don't fit are left out from the last
// day back.
constexpr size_t EVENT_TEXT = 288;

struct PackedEvent {
  uint8_t day;
  Calendar::Kind kind;
  Calendar::Icon icon;
};

struct Events {
  DayDate fetchedFor;
  uint8_t count, dateCount;
  uint8_t dateDays[Calendar::DATE_DAYS];
  PackedEvent items[Calendar::MAX_EVENTS];
  char text[EVENT_TEXT];
};

inline int eventDay(const char *fetchedFor, const char *date) {
  char day[Calendar::DATE];
  for (uint8_t i = 0; i < Calendar::DATE_DAYS; i++)
    if (Calendar::addDays(fetchedFor, i, day, sizeof(day)) && !strncmp(day, date, 10) &&
        strlen(date) == 10)
      return i;
  return -1;
}

inline Events packEvents(const Calendar::Events &events) {
  Events result = {};
  result.fetchedFor = encodeDayDate(events.fetchedFor);
  if (!result.fetchedFor.pairs[0] && !result.fetchedFor.pairs[1]) return {};
  size_t used = 0;
  auto fits = [&](const char *a, const char *b) {
    return used + strlen(a) + 1 + (b ? strlen(b) + 1 : 0) <= EVENT_TEXT;
  };
  auto append = [&](const char *text) {
    const size_t size = strlen(text) + 1;
    memcpy(result.text + used, text, size);
    used += size;
  };
  for (uint8_t i = 0; i < events.dateCount && i < Calendar::DATE_DAYS; i++) {
    const Calendar::HebrewDate &date = events.dates[i];
    const int day = eventDay(events.fetchedFor, date.date);
    if (day < 0 || !fits(date.text, nullptr)) continue;
    append(date.text);
    result.dateDays[result.dateCount++] = static_cast<uint8_t>(day);
  }
  for (uint8_t i = 0; i < events.count && i < Calendar::MAX_EVENTS; i++) {
    const Calendar::Event &event = events.items[i];
    const int day = eventDay(events.fetchedFor, event.date);
    if (day < 0) continue;
    if (!fits(event.title, event.hebrew)) break;
    append(event.title);
    append(event.hebrew);
    result.items[result.count++] = {static_cast<uint8_t>(day), event.kind, event.icon};
  }
  return result;
}

// Rebuilds the events; false for a corrupted snapshot.
inline bool unpackEvents(const Events &packed, Calendar::Events &events) {
  events = {};
  if (!decodeDayDate(packed.fetchedFor, events.fetchedFor)) return false;
  if (!events.fetchedFor[0]) return !packed.count && !packed.dateCount;
  if (packed.count > Calendar::MAX_EVENTS || packed.dateCount > Calendar::DATE_DAYS)
    return false;
  size_t position = 0;
  auto next = [&](char *out, size_t size) {
    if (position >= EVENT_TEXT) return false;
    const char *start = packed.text + position;
    const void *end = memchr(start, '\0', EVENT_TEXT - position);
    if (!end) return false;
    const size_t length = static_cast<const char *>(end) - start;
    if (length >= size) return false;
    memcpy(out, start, length + 1);
    position += length + 1;
    return true;
  };
  for (uint8_t i = 0; i < packed.dateCount; i++) {
    Calendar::HebrewDate &date = events.dates[i];
    if (packed.dateDays[i] >= Calendar::DATE_DAYS ||
        !Calendar::addDays(events.fetchedFor, packed.dateDays[i], date.date, sizeof(date.date)) ||
        !next(date.text, sizeof(date.text)))
      return false;
  }
  for (uint8_t i = 0; i < packed.count; i++) {
    const PackedEvent &item = packed.items[i];
    Calendar::Event &event = events.items[i];
    if (item.day >= Calendar::DATE_DAYS || item.kind > Calendar::Kind::None ||
        item.icon > Calendar::Icon::UsFlag ||
        !Calendar::addDays(events.fetchedFor, item.day, event.date, sizeof(event.date)) ||
        !next(event.title, sizeof(event.title)) || !next(event.hebrew, sizeof(event.hebrew)))
      return false;
    event.kind = item.kind;
    event.icon = item.icon;
  }
  events.count = packed.count;
  events.dateCount = packed.dateCount;
  return true;
}

struct Data {
  Weather weather;
  Hourly hourly;
  PressureHistory pressure;
  Events events;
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

static_assert(sizeof(Snapshot) <= 1792, "RTC cache exceeds its memory budget");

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