#pragma once
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace DataParse {
// Convert local ISO wall-clock time into a minute index; no timezone conversion.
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

// Day of week (0 = Sunday) for an ISO "YYYY-MM-DD..." date, or -1 if invalid.
inline int weekday(const char *date) {
  for (int i = 0; i < 10; i++) {
    const bool digit = date[i] >= '0' && date[i] <= '9';
    if ((i == 4 || i == 7) ? date[i] != '-' : !digit) return -1;
  }
  int year = atoi(date);
  const int month = atoi(date + 5), day = atoi(date + 8);
  if (month < 1 || month > 12 || day < 1 || day > 31) return -1;
  static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (month < 3) year--;
  return (year + year / 4 - year / 100 + year / 400 + offsets[month - 1] + day) % 7;
}

inline const char *windDirectionName(float degrees) {
  static const char *const directions[] = {
      "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
      "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
  if (!(degrees >= 0 && degrees <= 360)) return "--";
  return directions[static_cast<unsigned>((degrees + 11.25f) / 22.5f) % 16];
}

inline bool number(const char *text, float &value, bool inArray = false) {
  while (isspace(static_cast<unsigned char>(*text))) text++;
  if (!(*text == '-' || (*text >= '0' && *text <= '9'))) return false;
  char *end;
  const float parsed = strtof(text, &end);
  if (end == text || !isfinite(parsed)) return false;
  // strtof also accepts hex floats; the feed only uses decimal numbers.
  const char *digits = text + (*text == '-');
  if (*digits == '0' && (digits[1] == 'x' || digits[1] == 'X')) return false;
  while (isspace(static_cast<unsigned char>(*end))) end++;
  if (*end != ',' && (inArray ? *end != ']' : *end != '}' && *end != '\0')) return false;
  value = parsed;
  return true;
}

inline bool arrayNumber(const char *text, uint8_t index, float &value) {
  if (*text++ != '[') return false;
  for (uint8_t item = 0; item < index; item++) {
    while (*text && *text != ',' && *text != ']') text++;
    if (*text != ',') return false;
    text++;
  }
  return number(text, value, true);
}
}
