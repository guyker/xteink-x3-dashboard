#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace DataParse {
inline const char *windDirectionName(float degrees) {
  static const char *const directions[] = {
      "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
      "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
  if (!(degrees >= 0 && degrees <= 360)) return "--";
  return directions[static_cast<unsigned>((degrees + 11.25f) / 22.5f) % 16];
}

inline bool arrayNumber(const char *text, uint8_t index, float &value) {
  if (*text++ != '[') return false;
  for (uint8_t item = 0; item < index; item++) {
    while (*text && *text != ',' && *text != ']') text++;
    if (*text != ',') return false;
    text++;
  }
  while (isspace(static_cast<unsigned char>(*text))) text++;
  if (!(*text == '-' || (*text >= '0' && *text <= '9'))) return false;
  char *end;
  float parsed = strtof(text, &end);
  if (end == text) return false;
  while (isspace(static_cast<unsigned char>(*end))) end++;
  if (*end != ',' && *end != ']') return false;
  value = parsed;
  return true;
}

inline bool rssTitle(const char *text, size_t &searchFrom, size_t &start,
                     size_t &end) {
  const char *item = strstr(text + searchFrom, "<item>");
  if (!item) return false;
  const char *itemEnd = strstr(item, "</item>");
  const char *title = strstr(item, "<title>");
  if (!itemEnd || !title || title >= itemEnd) return false;
  title += 7;
  const char *titleEnd = strstr(title, "</title>");
  if (!titleEnd || titleEnd > itemEnd) return false;
  start = static_cast<size_t>(title - text);
  end = static_cast<size_t>(titleEnd - text);
  searchFrom = static_cast<size_t>(itemEnd - text) + 7;
  return true;
}

inline bool rssDescription(const char *text, size_t itemStart, size_t itemEnd,
                           size_t &start, size_t &end) {
  const char *item = strstr(text + itemStart, "<item>");
  if (!item || static_cast<size_t>(item - text) >= itemEnd) return false;
  const char *description = strstr(item, "<description>");
  if (!description || static_cast<size_t>(description - text) >= itemEnd)
    return false;
  description += 13;
  const char *descriptionEnd = strstr(description, "</description>");
  if (!descriptionEnd || static_cast<size_t>(descriptionEnd - text) >= itemEnd)
    return false;
  start = static_cast<size_t>(description - text);
  end = static_cast<size_t>(descriptionEnd - text);
  return true;
}
}
