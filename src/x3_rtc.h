#pragma once
#include <stdint.h>

namespace X3Rtc {
inline int decimal(uint8_t bcd) {
  const int tens = bcd >> 4, ones = bcd & 0x0f;
  return tens <= 9 && ones <= 9 ? tens * 10 + ones : -1;
}

inline bool decodeUtc(const uint8_t (&registers)[16], int64_t &timestamp) {
  if (registers[0x0f] & 0x80) return false;  // Oscillator stopped; time is not valid.
  const int seconds = decimal(registers[0] & 0x7f);
  const int minutes = decimal(registers[1] & 0x7f);
  int hours;
  if (registers[2] & 0x40) {
    const int hour12 = decimal(registers[2] & 0x1f);
    if (hour12 < 1 || hour12 > 12) return false;
    hours = hour12 % 12 + (registers[2] & 0x20 ? 12 : 0);
  } else {
    hours = decimal(registers[2] & 0x3f);
  }
  const int day = decimal(registers[4] & 0x3f);
  const int month = decimal(registers[5] & 0x1f);
  const int year = decimal(registers[6]);
  if (seconds < 0 || seconds > 59 || minutes < 0 || minutes > 59 ||
      hours < 0 || hours > 23 || month < 1 || month > 12 || day < 1 ||
      year < 24 || (registers[5] & 0x80)) return false;

  static const uint16_t monthStart[] = {0, 31, 59, 90, 120, 151, 181,
                                       212, 243, 273, 304, 334, 365};
  const bool leap = year % 4 == 0;
  if (day > monthStart[month] - monthStart[month - 1] + (leap && month == 2))
    return false;
  // Midnight UTC on 2000-01-01 is 10,957 days after the Unix epoch.
  const int days = 10957 + 365 * year + (year + 3) / 4 +
                   monthStart[month - 1] + (leap && month > 2) + day - 1;
  timestamp = 86400LL * days + hours * 3600 + minutes * 60 + seconds;
  return true;
}
}
