#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hebrew_text.h"

// Calendar events for the header and the event icon: Jewish and Israeli days
// from the Hebcal API (Israel schedule) and US holidays from built-in rules.
namespace Calendar {

// The screens show events for today and the next two days only. Three years
// of Hebcal data had at most 6 events in any three days.
constexpr uint8_t MAX_EVENTS = 8, DATE = 11, TITLE = 40, HEBREW = 40;
constexpr uint8_t DATE_DAYS = 3;

// Lower values are shown first when several events share a day.
enum class Kind : uint8_t {
  Major, Modern, UsFederal, Fast, Minor, UsObservance, RoshChodesh, None
};

enum class Icon : uint8_t {
  None, Menorah, Apple, Dove, Hut, Scroll, Matzah, Sheaf, Masks, Tree, Fire, Heart,
  Candle, Crescent, Books, Star, Bouquet, Shamrock, Egg, Pumpkin, Turkey, ChristmasTree,
  Fireworks, Party, Tie, IsraelFlag, UsFlag
};

struct Event {
  char date[DATE];      // YYYY-MM-DD
  char title[TITLE];    // English
  char hebrew[HEBREW];  // HebrewSans codes in visual order; empty if none
  Kind kind;
  Icon icon;
};

struct HebrewDate {
  char date[DATE];
  char text[HEBREW];
};

// Plain data so it can live in RTC memory.
struct Events {
  char fetchedFor[DATE];  // Local date of the last successful fetch.
  uint8_t count;
  Event items[MAX_EVENTS];
  uint8_t dateCount;
  HebrewDate dates[DATE_DAYS];
};

inline const char *hebrewDateOn(const Events &events, const char *date) {
  for (uint8_t i = 0; i < events.dateCount && i < DATE_DAYS; i++)
    if (!strcmp(events.dates[i].date, date)) return events.dates[i].text;
  return nullptr;
}

inline bool contains(const char *text, const char *part) { return strstr(text, part) != nullptr; }

// Icon for a Hebcal English title.
inline Icon jewishIcon(const char *title) {
  if (contains(title, "Chanukah")) return Icon::Menorah;
  if (contains(title, "LaBehemot")) return Icon::Star;
  if (contains(title, "Rosh Hashana")) return Icon::Apple;
  if (contains(title, "Yom Kippur")) return Icon::Dove;
  if (contains(title, "Sukkot")) return Icon::Hut;
  if (contains(title, "Shmini Atzeret") || contains(title, "Simchat Torah")) return Icon::Scroll;
  if (contains(title, "Pesach")) return Icon::Matzah;
  if (contains(title, "Shavuot")) return Icon::Sheaf;
  if (contains(title, "Purim")) return Icon::Masks;
  if (contains(title, "Tu BiShvat")) return Icon::Tree;
  if (contains(title, "Lag BaOmer")) return Icon::Fire;
  if (contains(title, "Tu B'Av")) return Icon::Heart;
  if (contains(title, "Yom HaAtzma")) return Icon::IsraelFlag;
  if (contains(title, "Yom HaShoah") || contains(title, "Yom HaZikaron") ||
      contains(title, "Memorial") || contains(title, "Tzom") || contains(title, "Ta'anit") ||
      contains(title, "Asara") || contains(title, "Tish'a")) return Icon::Candle;
  if (contains(title, "Rosh Chodesh")) return Icon::Crescent;
  if (contains(title, "Hebrew Language") || contains(title, "Selichot")) return Icon::Books;
  if (contains(title, "Family Day")) return Icon::Bouquet;
  return Icon::Star;
}

namespace detail {

inline const char *skipSpace(const char *p) {
  while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
  return p;
}

inline void appendUtf8(uint32_t cp, char *out, size_t &length, size_t size) {
  char bytes[3];
  size_t n;
  if (cp < 0x80) {
    bytes[0] = static_cast<char>(cp);
    n = 1;
  } else if (cp < 0x800) {
    bytes[0] = static_cast<char>(0xC0 | (cp >> 6));
    bytes[1] = static_cast<char>(0x80 | (cp & 0x3F));
    n = 2;
  } else {
    bytes[0] = static_cast<char>(0xE0 | (cp >> 12));
    bytes[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    bytes[2] = static_cast<char>(0x80 | (cp & 0x3F));
    n = 3;
  }
  for (size_t i = 0; i < n && length + 1 < size; i++) out[length++] = bytes[i];
}

// Drops a multibyte character cut short at the end of `out` by truncation.
inline void trimPartialUtf8(char *out, size_t &length) {
  size_t start = length, continuation = 0;
  while (start > 0 && continuation < 3 &&
         (static_cast<uint8_t>(out[start - 1]) & 0xC0) == 0x80) {
    start--;
    continuation++;
  }
  if (start == 0) return;
  const uint8_t lead = static_cast<uint8_t>(out[start - 1]);
  const size_t expected = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
  if (continuation < expected) length = start - 1;
}

// Reads a JSON string at `p` (on its opening quote) into `out`, truncating to
// fit without splitting a UTF-8 character. Returns the position after the
// closing quote, or nullptr if malformed.
inline const char *readString(const char *p, char *out, size_t size) {
  if (*p++ != '"') return nullptr;
  size_t length = 0;
  while (*p && *p != '"') {
    if (*p != '\\') {
      if (length + 1 < size) out[length++] = *p;
      p++;
      continue;
    }
    p++;
    if (*p == 'u') {
      char hex[5] = {0};
      for (int i = 0; i < 4; i++) {
        if (!p[1 + i]) return nullptr;
        hex[i] = p[1 + i];
      }
      const uint32_t cp = static_cast<uint32_t>(strtoul(hex, nullptr, 16));
      // Surrogates (characters beyond the BMP, such as emoji) have no glyph
      // here and would encode as invalid UTF-8: both halves are dropped.
      if (cp < 0xD800 || cp > 0xDFFF) appendUtf8(cp, out, length, size);
      p += 5;
      continue;
    }
    if (!*p) return nullptr;
    const char c = *p == 'n' ? ' ' : *p == 't' ? ' ' : *p;
    if (length + 1 < size) out[length++] = c;
    p++;
  }
  if (*p != '"') return nullptr;
  if (size) {
    if (length + 1 >= size) trimPartialUtf8(out, length);
    out[length] = '\0';
  }
  return p + 1;
}

// Skips any JSON value. Returns the position after it, or nullptr if malformed.
inline const char *skipValue(const char *p) {
  p = skipSpace(p);
  if (*p == '"') {
    for (p++; *p && *p != '"'; p++)
      if (*p == '\\' && !*++p) return nullptr;
    return *p ? p + 1 : nullptr;
  }
  if (*p == '{' || *p == '[') {
    int depth = 0;
    for (; *p; p++) {
      if (*p == '"') {
        p = skipValue(p);
        if (!p) return nullptr;
        p--;
      } else if (*p == '{' || *p == '[') {
        depth++;
      } else if (*p == '}' || *p == ']') {
        if (--depth == 0) return p + 1;
      }
    }
    return nullptr;
  }
  while (*p && *p != ',' && *p != '}' && *p != ']') p++;
  return p;
}

}  // namespace detail

// Parses a Hebcal JSON response, keeping Hebrew dates, holidays, fasts and Rosh Chodesh.
// Returns false (leaving `out` unchanged) if the response is malformed.
inline bool parseHebcal(const char *json, const char *fetchedFor, Events &out) {
  using namespace detail;
  const char *p = strstr(json, "\"items\"");
  if (!p) return false;
  p = skipSpace(p + 7);
  if (*p++ != ':') return false;
  p = skipSpace(p);
  if (*p++ != '[') return false;
  Events result = {};
  snprintf(result.fetchedFor, sizeof(result.fetchedFor), "%s", fetchedFor);
  for (;;) {
    p = skipSpace(p);
    if (*p == ']') break;
    if (*p == ',') {
      p++;
      continue;
    }
    if (*p++ != '{') return false;
    char date[DATE] = "", title[TITLE] = "", hebrew[96] = "", category[16] = "",
         subcat[16] = "";
    for (;;) {
      p = skipSpace(p);
      if (*p == '}') {
        p++;
        break;
      }
      if (*p == ',') {
        p++;
        continue;
      }
      char key[16];
      p = readString(p, key, sizeof(key));
      if (!p) return false;
      p = skipSpace(p);
      if (*p++ != ':') return false;
      p = skipSpace(p);
      char *target = nullptr;
      size_t size = 0;
      if (!strcmp(key, "date")) target = date, size = sizeof(date);
      else if (!strcmp(key, "title")) target = title, size = sizeof(title);
      else if (!strcmp(key, "hebrew")) target = hebrew, size = sizeof(hebrew);
      else if (!strcmp(key, "category")) target = category, size = sizeof(category);
      else if (!strcmp(key, "subcat")) target = subcat, size = sizeof(subcat);
      p = target && *p == '"' ? readString(p, target, size) : skipValue(p);
      if (!p) return false;
    }
    if (!strcmp(category, "hebdate")) {
      if (strlen(date) == 10 && result.dateCount < DATE_DAYS) {
        HebrewDate &entry = result.dates[result.dateCount];
        if (Hebrew::toVisual(hebrew, entry.text, sizeof(entry.text))) {
          memcpy(entry.date, date, DATE);
          result.dateCount++;
        }
      }
      continue;
    }
    Kind kind = Kind::None;
    if (!strcmp(category, "roshchodesh")) kind = Kind::RoshChodesh;
    else if (!strcmp(category, "holiday")) {
      if (!strcmp(subcat, "major")) kind = Kind::Major;
      else if (!strcmp(subcat, "modern")) kind = Kind::Modern;
      else if (!strcmp(subcat, "fast")) kind = Kind::Fast;
      else if (!strcmp(subcat, "minor")) kind = Kind::Minor;
    }
    if (kind == Kind::None || strlen(date) < 10 || !title[0] || result.count >= MAX_EVENTS)
      continue;
    Event &event = result.items[result.count++];
    memcpy(event.date, date, 10);
    event.date[10] = '\0';
    snprintf(event.title, sizeof(event.title), "%s", title);
    if (!Hebrew::toVisual(hebrew, event.hebrew, sizeof(event.hebrew))) event.hebrew[0] = '\0';
    event.kind = kind;
    event.icon = jewishIcon(title);
  }
  if (!hebrewDateOn(result, fetchedFor)) return false;
  out = result;
  return true;
}

// Writes the YYYY-MM-DD date `days` (0..365) after `date` into `out`.
inline bool addDays(const char *date, int days, char *out, size_t size) {
  if (strlen(date) < 10 || date[4] != '-' || date[7] != '-' || days < 0 || days > 365)
    return false;
  int y = atoi(date), m = atoi(date + 5), d = atoi(date + 8);
  if (y < 1 || m < 1 || m > 12 || d < 1) return false;
  auto length = [](int year, int month) {
    static const int lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return lengths[month - 1] +
           (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
  };
  if (d > length(y, m)) return false;
  for (d += days; d > length(y, m);) {
    d -= length(y, m);
    if (++m > 12) {
      m = 1;
      y++;
    }
  }
  return snprintf(out, size, "%04d-%02d-%02d", y, m, d) == 10;
}

// Day of week (0 = Sunday) for a Gregorian date.
inline int dayOfWeek(int y, int m, int d) {
  static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y--;
  return (y + y / 4 - y / 100 + y / 400 + offsets[m - 1] + d) % 7;
}

// Day of the month of the nth (1-based) `weekday`, or of the last one if n is 0.
inline int nthWeekday(int y, int m, int weekday, int n) {
  if (n > 0) return 1 + (weekday - dayOfWeek(y, m, 1) + 7) % 7 + 7 * (n - 1);
  static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const int last = days[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
  return last - (dayOfWeek(y, m, last) - weekday + 7) % 7;
}

// Western (Gregorian) Easter Sunday, as month * 100 + day.
inline int easter(int y) {
  const int a = y % 19, b = y / 100, c = y % 100, d = b / 4, e = b % 4;
  const int f = (b + 8) / 25, g = (b - f + 1) / 3, h = (19 * a + b - d - g + 15) % 30;
  const int i = c / 4, k = c % 4, l = (32 + 2 * e + 2 * i - h - k) % 7;
  const int m = (a + 11 * h + 22 * l) / 451;
  const int month = (h + l - 7 * m + 114) / 31, day = (h + l - 7 * m + 114) % 31 + 1;
  return month * 100 + day;
}

// US federal holidays (on their calendar dates, not the observed weekday) and
// popular observances. Fills `out` and returns true if `date` is one of them.
inline bool usHoliday(const char *date, Event &out) {
  if (strlen(date) < 10 || date[4] != '-' || date[7] != '-') return false;
  const int y = atoi(date), m = atoi(date + 5), d = atoi(date + 8);
  if (y < 1900 || m < 1 || m > 12 || d < 1 || d > 31) return false;
  constexpr int MON = 1, THU = 4, SUN = 0;
  struct Rule {
    int month, day;  // fixed date, or day 0 with a weekday rule
    int weekday, nth;
    const char *title;
    Kind kind;
    Icon icon;
  };
  static const Rule rules[] = {
      {1, 1, 0, 0, "New Year's Day", Kind::UsFederal, Icon::Party},
      {1, 0, MON, 3, "Martin Luther King Jr. Day", Kind::UsFederal, Icon::UsFlag},
      {2, 14, 0, 0, "Valentine's Day", Kind::UsObservance, Icon::Heart},
      {2, 0, MON, 3, "Presidents' Day", Kind::UsFederal, Icon::UsFlag},
      {3, 17, 0, 0, "St. Patrick's Day", Kind::UsObservance, Icon::Shamrock},
      {5, 0, SUN, 2, "Mother's Day", Kind::UsObservance, Icon::Bouquet},
      {5, 0, MON, 0, "Memorial Day", Kind::UsFederal, Icon::UsFlag},
      {6, 0, SUN, 3, "Father's Day", Kind::UsObservance, Icon::Tie},
      {6, 19, 0, 0, "Juneteenth", Kind::UsFederal, Icon::UsFlag},
      {7, 4, 0, 0, "Independence Day", Kind::UsFederal, Icon::Fireworks},
      {9, 0, MON, 1, "Labor Day", Kind::UsFederal, Icon::UsFlag},
      {10, 0, MON, 2, "Columbus Day", Kind::UsFederal, Icon::UsFlag},
      {10, 31, 0, 0, "Halloween", Kind::UsObservance, Icon::Pumpkin},
      {11, 11, 0, 0, "Veterans Day", Kind::UsFederal, Icon::UsFlag},
      {11, 0, THU, 4, "Thanksgiving", Kind::UsFederal, Icon::Turkey},
      {12, 24, 0, 0, "Christmas Eve", Kind::UsObservance, Icon::ChristmasTree},
      {12, 25, 0, 0, "Christmas", Kind::UsFederal, Icon::ChristmasTree},
      {12, 31, 0, 0, "New Year's Eve", Kind::UsObservance, Icon::Fireworks},
  };
  const Rule *match = nullptr;
  // On a shared date (June 19 is also Father's Day when it is a Sunday) the
  // higher-priority kind wins, so a federal holiday beats an observance.
  for (const Rule &rule : rules) {
    if (rule.month != m) continue;
    const int day = rule.day ? rule.day : nthWeekday(y, m, rule.weekday, rule.nth);
    if (day == d && (!match || rule.kind < match->kind)) match = &rule;
  }
  static const Rule easterRule = {0, 0, 0, 0, "Easter", Kind::UsObservance, Icon::Egg};
  if (!match && easter(y) == m * 100 + d) match = &easterRule;
  if (!match) return false;
  out = {};
  memcpy(out.date, date, 10);
  snprintf(out.title, sizeof(out.title), "%s", match->title);
  out.kind = match->kind;
  out.icon = match->icon;
  return true;
}

// Day of the month of the June (june = true) or December solstice in Israel
// time (IDT in June, IST in December). Meeus, Astronomical Algorithms ch. 27,
// accurate to about a minute for 2000-3000.
inline int solsticeDay(int year, bool june) {
  const double y = (year - 2000) / 1000.0;
  const double mean = june ?
      2451716.56767 + 365241.62603 * y + 0.00325 * y * y + 0.00888 * y * y * y -
          0.00030 * y * y * y * y :
      2451900.05952 + 365242.74049 * y - 0.06223 * y * y - 0.00823 * y * y * y +
          0.00032 * y * y * y * y;
  static const float terms[][3] = {
      {485, 324.96f, 1934.136f}, {203, 337.23f, 32964.467f}, {199, 342.08f, 20.186f},
      {182, 27.85f, 445267.112f}, {156, 73.14f, 45036.886f}, {136, 171.52f, 22518.443f},
      {77, 222.54f, 65928.934f}, {74, 296.72f, 3034.906f}, {70, 243.58f, 9037.513f},
      {58, 119.81f, 33718.147f}, {52, 297.17f, 150.678f}, {50, 21.02f, 2281.232f},
      {45, 247.54f, 29929.562f}, {44, 325.15f, 31555.956f}, {29, 60.93f, 4443.417f},
      {18, 155.12f, 67555.328f}, {17, 288.79f, 4562.452f}, {16, 198.04f, 62894.029f},
      {14, 199.76f, 31436.921f}, {12, 95.39f, 14577.848f}, {12, 287.11f, 31931.756f},
      {12, 320.81f, 34777.259f}, {9, 227.73f, 1222.114f}, {8, 15.45f, 16859.074f}};
  constexpr double RAD = 3.14159265358979 / 180;
  const double t = (mean - 2451545.0) / 36525;
  const double w = (35999.373 * t - 2.47) * RAD;
  const double lambda = 1 + 0.0334 * cos(w) + 0.0007 * cos(2 * w);
  double s = 0;
  for (const auto &term : terms) s += term[0] * cos((term[1] + term[2] * t) * RAD);
  const double utc = mean + 0.00001 * s / lambda - 70.0 / 86400;  // TT to UTC (~70 s).
  const double local = utc + (june ? 3.0 : 2.0) / 24;
  const int month = june ? 6 : 12;
  // Julian day of the 1st of the month at 0h UT (valid 1901-2099).
  const double first = 367.0 * year - (7 * (year + (month + 9) / 12)) / 4 + (275 * month) / 9 +
                       1721013.5 + 1;
  return static_cast<int>(floor(local - first)) + 1;
}

// A built-in, offline "interesting date" note for `date` (English), or nullptr.
// Notes add to the header and never replace an event.
inline const char *notableDate(const char *date) {
  if (strlen(date) < 10 || date[4] != '-' || date[7] != '-') return nullptr;
  const int y = atoi(date), m = atoi(date + 5), d = atoi(date + 8);
  if (y < 1900 || m < 1 || m > 12 || d < 1 || d > 31) return nullptr;
  constexpr int TUE = 2;
  struct Note {
    int month, day;  // fixed date, or day 0 with a weekday rule
    int weekday, nth;
    const char *text;
  };
  static const Note notes[] = {
      {1, 4, 0, 0, "World Braille Day"},
      {1, 27, 0, 0, "Holocaust Remembrance (UN)"},
      {2, 11, 0, 0, "Women in Science Day"},
      {2, 29, 0, 0, "Leap Day"},
      {3, 14, 0, 0, "Pi Day"},
      {3, 22, 0, 0, "World Water Day"},
      {4, 12, 0, 0, "First human in space, 1961"},
      {4, 22, 0, 0, "Earth Day"},
      {5, 4, 0, 0, "Star Wars Day"},
      {5, 20, 0, 0, "World Bee Day"},
      {6, 5, 0, 0, "World Environment Day"},
      {7, 20, 0, 0, "Moon landing, 1969"},
      {8, 12, 0, 0, "Perseid meteors peak"},
      {9, 19, 0, 0, "Talk Like a Pirate Day"},
      {10, 0, TUE, 2, "Ada Lovelace Day"},
      {10, 4, 0, 0, "Sputnik launched, 1957"},
      {11, 9, 0, 0, "Berlin Wall fell, 1989"},
      {12, 10, 0, 0, "Nobel Prize Day"},
  };
  for (const Note &note : notes)
    if (note.month == m && (note.day ? note.day : nthWeekday(y, m, note.weekday, note.nth)) == d)
      return note.text;
  if (m == 6 && d >= 19 && d <= 22 && d == solsticeDay(y, true)) return "Longest day of the year";
  if (m == 12 && d >= 20 && d <= 23 && d == solsticeDay(y, false))
    return "Shortest day of the year";
  // Programmers' Day: day 256 of the year (Sep 13, or Sep 12 in leap years).
  const bool leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
  if (m == 9 && d == (leap ? 12 : 13)) return "Programmers' Day";
  return nullptr;
}

// The day's events in display order (by kind, then source order), at most `max`.
inline uint8_t eventsOn(const Events &events, const char *date, Event *out, uint8_t max) {
  Event us;
  const bool hasUs = usHoliday(date, us);
  uint8_t written = 0;
  for (uint8_t rank = 0; rank < static_cast<uint8_t>(Kind::None) && written < max; rank++) {
    for (uint8_t i = 0; i < events.count && i < MAX_EVENTS && written < max; i++) {
      const Event &event = events.items[i];
      if (static_cast<uint8_t>(event.kind) == rank && !strncmp(event.date, date, 10))
        out[written++] = event;
    }
    if (hasUs && static_cast<uint8_t>(us.kind) == rank && written < max) out[written++] = us;
  }
  return written;
}

}  // namespace Calendar
