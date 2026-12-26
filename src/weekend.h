#pragma once
#include <stdint.h>

// Friday and Saturday parts of the day for the header weekend icon.
namespace Weekend {

enum class Phase : uint8_t { None, FridayDay, FridayEve, Shabbat, SaturdayNight };

// Candle lighting and Havdalah relative to sunset, in minutes (Israel custom,
// approximate; Hebcal is not needed for an icon).
constexpr int CANDLES_BEFORE_SUNSET = 40, HAVDALAH_AFTER_SUNSET = 40;
constexpr int DEFAULT_SUNSET = 18 * 60;

// Approximate local sunset in Kfar Saba (Israel time, DST included) for a
// month 1-12, used when the forecast has no sun times; else DEFAULT_SUNSET.
inline int typicalSunset(int month) {
  static const int sunsets[] = {17 * 60, 17 * 60 + 20, 17 * 60 + 50, 19 * 60 + 5,
                                19 * 60 + 30, 19 * 60 + 45, 19 * 60 + 45, 19 * 60 + 20,
                                18 * 60 + 45, 18 * 60, 16 * 60 + 45, 16 * 60 + 40};
  return month >= 1 && month <= 12 ? sunsets[month - 1] : DEFAULT_SUNSET;
}

// `weekday` 0 = Sunday; `minute` and `sunset` are minutes after local midnight.
// A negative sunset (unknown) uses 18:00.
inline Phase phase(int weekday, int minute, int sunset) {
  if (minute < 0 || minute >= 24 * 60) return Phase::None;
  if (sunset < 0 || sunset >= 24 * 60) sunset = DEFAULT_SUNSET;
  if (weekday == 5)
    return minute < sunset - CANDLES_BEFORE_SUNSET ? Phase::FridayDay : Phase::FridayEve;
  if (weekday == 6)
    return minute < sunset + HAVDALAH_AFTER_SUNSET ? Phase::Shabbat : Phase::SaturdayNight;
  return Phase::None;
}

}  // namespace Weekend
