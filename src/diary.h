#pragma once

#include <stdint.h>
#include "navigation.h"

namespace Diary {
constexpr unsigned DAYS = 30;
constexpr unsigned VIEWS = static_cast<unsigned>(Navigation::View::Count);

struct Day {
  uint32_t date = 0;  // Local days since Unix epoch.
  uint32_t awakeSeconds = 0;
  uint16_t wakes = 0, timer = 0, power = 0, abnormal = 0;
  uint16_t wifiOk = 0, wifiFailed = 0, feedsOk = 0, feedsFailed = 0;
  uint16_t failedFeeds = 0;
  int8_t battery = -1, rssi = 0;
  uint8_t charged = 0;
  uint8_t opens[VIEWS] = {};
};

struct Session {
  uint16_t attempted = 0, succeeded = 0;
  int8_t rssi = 0;
  bool wifiAttempted = false, wifiOk = false;
};

inline void increment(uint16_t &value) { if (value != UINT16_MAX) ++value; }
inline void record(Day &day, bool timer, bool power, bool abnormal, uint32_t seconds,
                   int8_t battery, bool charging, const Session &session) {
  increment(day.wakes);
  if (timer) increment(day.timer);
  if (power) increment(day.power);
  if (abnormal) increment(day.abnormal);
  day.awakeSeconds += seconds > UINT32_MAX - day.awakeSeconds
                         ? UINT32_MAX - day.awakeSeconds : seconds;
  if (battery >= 0 && battery <= 100) day.battery = battery;
  day.charged |= charging;
  if (session.wifiAttempted) increment(session.wifiOk ? day.wifiOk : day.wifiFailed);
  if (session.rssi < 0) day.rssi = session.rssi;
  day.failedFeeds |= session.attempted & ~session.succeeded;
  for (uint16_t bit = 1; bit; bit <<= 1)
    if (session.attempted & bit)
      increment((session.succeeded & bit) ? day.feedsOk : day.feedsFailed);
}

inline unsigned slot(uint32_t date) { return date % DAYS; }

inline bool valid(const Day &day) {
  return day.date && day.battery >= -1 && day.battery <= 100 &&
         day.charged <= 1 && day.rssi <= 0 && day.timer <= day.wakes &&
         day.power <= day.wakes && day.abnormal <= day.wakes;
}
}
