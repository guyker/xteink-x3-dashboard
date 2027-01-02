// The Gazette: a newspaper masthead, a fixed "AND TODAY" column from the other
// dashboards and a right column showing one of the day's historical sections.
#include "then_here_view.h"

#include <time.h>
#include "config.h"
#include "draw_common.h"
#include "fonts.h"
#include "schedule.h"
#include "weather_codes.h"

namespace ThenHereView {
using ThenHere::Section;
constexpr int LEFT = 36, LEFT_END = 326, COLUMN = 366, RIGHT = 756, SPAN = RIGHT - COLUMN,
              TOP = 162, BOTTOM = 474;

static int width(const char *visual) {
  int16_t x, y;
  uint16_t w, h;
  canvas.getTextBounds(visual, 0, 0, &x, &y, &w, &h);
  return w + x;
}

static void right(int x, int y, const char *visual) {
  canvas.setCursor(x - width(visual), y);
  canvas.print(visual);
}

static bool visualLine(const char *text, char (&out)[65]) {
  if (Hebrew::toVisual(text, out, sizeof(out))) return true;
  // A wrapped line can contain only a number or punctuation.
  const size_t size = strlen(text);
  if (size >= sizeof(out) || strspn(text, " 0123456789():-'.,") != size) return false;
  memcpy(out, text, size + 1);
  return true;
}

// Wraps right-to-left text ending at x and returns the baseline after the last
// line. With paint false it only measures, so callers can skip blocks that
// would not fit above `bottom`.
static int lines(const char *text, const GFXfont &font, int x, int y, int span, int step,
                 int bottom = BOTTOM, bool paint = true) {
  canvas.setFont(&font);
  while (*text && y <= bottom) {
    char visual[65] = {}, best[65] = {};
    const char *end = text;
    for (const char *at = text; ; ++at) {
      if (*at != ' ' && *at) continue;
      char logical[ThenHere::HEADLINE];
      const size_t bytes = at - text;
      if (bytes >= sizeof(logical)) break;
      memcpy(logical, text, bytes);
      logical[bytes] = 0;
      if (visualLine(logical, visual)) {
        if (width(visual) > span) break;
        strcpy(best, visual);
        end = at;
      }
      if (!*at) break;
    }
    if (end == text) break;
    if (paint) right(x, y, best);
    y += step;
    while (*end == ' ') ++end;
    text = end;
  }
  return y;
}

static bool fits(const char *text, const GFXfont &font, int span, int step, int y,
                 int bottom) {
  const int end = lines(text, font, RIGHT, y, span, step, 10000, false);
  return end - step <= bottom;
}

// Left-to-right wrapping for the English column; ends the last line with "...".
static int english(const char *text, const GFXfont *font, int x, int y, int span, int step,
                   uint8_t maxLines) {
  String rest = text;
  rest.trim();
  for (uint8_t line = 0; rest.length() && line < maxLines; ++line) {
    int cut = rest.length();
    while (textWidth(rest.substring(0, cut), font) > span) {
      const int space = rest.lastIndexOf(' ', cut - 1);
      if (space <= 0) break;
      cut = space;
    }
    String shown = rest.substring(0, cut);
    rest = rest.substring(cut);
    rest.trim();
    if (rest.length() && line + 1 == maxLines) {
      while (shown.length() && textWidth(shown + "...", font) > span)
        shown.remove(shown.length() - 1);
      shown += "...";
    }
    drawText(shown, x, y, font);
    y += step;
  }
  return y;
}

static bool hebrewText(const char *text) {
  for (const auto *p = reinterpret_cast<const uint8_t *>(text); *p; ++p)
    if (*p == 0xD7) return true;
  return false;
}

static int tag(const char *label, int y) {
  const int w = textWidth(label, &FreeSansBold9pt7b) + 12;
  canvas.fillRect(LEFT, y - 14, w, 19, 0);
  drawText(label, LEFT + 6, y, &FreeSansBold9pt7b, Align::Left, 1, 1);
  canvas.setTextColor(0);  // drawText leaves its colour set.
  return y + 26;
}

// The forecast for the day of the latest observation (not the clock, so a
// wrong clock can't pick another day).
static const ForecastDay *today(const WeatherReport &weather) {
  if (weather.observedAt.length() < 10) return nullptr;
  const String date = weather.observedAt.substring(0, 10);
  for (const auto &forecast : weather.forecast)
    if (forecast.date == date) return &forecast;
  return nullptr;
}

static void andToday(const Dashboard &data) {
  drawText("AND TODAY", LEFT, TOP, &FreeSansBold12pt7b);
  canvas.fillRect(LEFT, TOP + 8, LEFT_END - LEFT, 2, 0);
  int y = TOP + 40;
  const int span = LEFT_END - LEFT;
  if (data.weather.available) {
    if (const ForecastDay *day = today(data.weather)) {
      y = tag("WEATHER", y);
      int16_t x = drawTemperature(day->highC, LEFT, y, &FreeSansBold12pt7b);
      x = drawText(" / ", x, y, &FreeSans12pt7b);
      x = drawTemperature(day->lowC, x, y, &FreeSans12pt7b);
      drawText(String("  ") + WeatherCodes::description(day->weatherCode), x, y,
               &FreeSans9pt7b);
      y += 24;
      const auto *sun = Timeline::sunDayAt(data.weather.sun, FORECAST_DAYS,
                                           DataParse::minuteOf((day->date + "T12:00").c_str()));
      if (sun) {
        const int minute = static_cast<int>(sun->set % 1440);
        char text[24];
        snprintf(text, sizeof(text), "Sunset %02d:%02d", minute / 60, minute % 60);
        drawText(text, LEFT, y, &FreeSans9pt7b);
        y += 22;
      }
      y += 12;
    }
  }
  if (data.sport.available && data.sport.story[0] && y < 420) {
    y = tag("TENNIS", y);
    y = english(data.sport.story, &FreeSans12pt7b, LEFT, y, span, 24, 2) + 12;
  }
  if (data.tech.available && data.tech.leadTitle[0] && y < 420) {
    y = tag("TECH", y);
    y = english(data.tech.leadTitle, &FreeSans12pt7b, LEFT, y, span, 24, 2) + 12;
  }
  const char *search = data.trends.il.searches[0].title;
  const bool searchDrawable =
      hebrewText(search) ? lines(search, HebrewSansFont, LEFT_END, 0, span, 30, 0, false) > 0
                         : search[0] != 0;
  if (data.trends.available && searchDrawable && y < 440) {
    y = tag("ISRAEL SEARCHES", y);
    if (hebrewText(search)) lines(search, HebrewSansFont, LEFT_END, y, span, 30, BOTTOM);
    else english(search, &FreeSans12pt7b, LEFT, y, span, 24, 1);
  }
}

// A black badge with white Hebrew text, right-aligned at x; returns its left edge.
static int badge(const char *text, int x, int y) {
  char visual[65];
  if (!Hebrew::toVisual(text, visual, sizeof(visual))) return x;
  canvas.setFont(&HebrewSmallFont);
  const int w = width(visual) + 14;
  canvas.fillRect(x - w, y - 20, w, 28, 0);
  canvas.setTextColor(1);
  right(x - 7, y, visual);
  canvas.setTextColor(0);
  return x - w;
}

static int yearBadge(int year, int currentYear, int y) {
  char years[16], text[40];
  ThenHere::yearsText(currentYear - year, years);
  snprintf(text, sizeof(text), "לפני %s", years);
  const int left = badge(text, RIGHT, y);
  char number[8];
  snprintf(number, sizeof(number), "%d", year);
  drawText(number, left - 10, y + 2, &FreeSansBold18pt7b, Align::Right);
  return left - 10 - textWidth(number, &FreeSansBold18pt7b);
}

// Rows of "<year> <text>": the year on the left, the text right-aligned.
template <size_t N>
static int yearRows(const int16_t *years, const char (*texts)[N], int y, int bottom) {
  for (unsigned i = 0; i < ThenHere::ROWS; ++i) {
    if (!texts[i][0]) continue;
    if (!fits(texts[i], HebrewSmallFont, SPAN - 62, 24, y, bottom)) break;
    char year[8];
    snprintf(year, sizeof(year), "%d", years[i + 1]);
    drawText(year, COLUMN, y, &FreeSansBold9pt7b);
    y = lines(texts[i], HebrewSmallFont, RIGHT, y, SPAN - 62, 24) + 6;
  }
  return y;
}

static void newspaper(const ThenHere::Report &r, int currentYear) {
  char kicker[120], years[16], date[16];
  const int year = static_cast<int>(r.edition / 10000);
  ThenHere::yearsText(currentYear - year, years);
  snprintf(date, sizeof(date), "%lu.%lu.%d", static_cast<unsigned long>(r.edition % 100),
           static_cast<unsigned long>(r.edition / 100 % 100), year);
  snprintf(kicker, sizeof(kicker), "לפני %s - %s, %s", years, r.paper, date);
  int y = lines(kicker, HebrewSmallFont, RIGHT, TOP, SPAN, 26);
  canvas.drawFastHLine(COLUMN, y - 18, SPAN, 0);
  y = lines(r.headline, HebrewTitleFont, RIGHT, y + 18, SPAN, 38);
  if (r.subhead[0] && fits(r.subhead, HebrewSansFont, SPAN, 30, y, BOTTOM))
    y = lines(r.subhead, HebrewSansFont, RIGHT, y, SPAN, 30);
  if (r.summary[0]) lines(r.summary, HebrewSmallFont, RIGHT, y + 4, SPAN, 25);
}

static void wikipedia(const ThenHere::Report &r, int currentYear) {
  char text[80];
  snprintf(text, sizeof(text), "עוד ב-%s", r.day[0] ? r.day : "יום זה");
  lines(text, HebrewSmallFont, RIGHT, TOP, SPAN, 26);
  yearBadge(r.wikiYear[0], currentYear, TOP + 38);
  int y = lines(r.wikiLead, HebrewSansFont, RIGHT, TOP + 76, SPAN, 30, 380);
  canvas.drawFastHLine(COLUMN, y - 14, SPAN, 0);
  yearRows(r.wikiYear, r.wiki, y + 10, 440);
  canvas.drawFastHLine(COLUMN, 449, SPAN, 0);
  drawText("CC BY-SA 4.0", COLUMN, 470, &FreeSans9pt7b);
  snprintf(text, sizeof(text), "מתוך ויקיפדיה, הערך %s", r.day[0] ? r.day : "היום");
  lines(text, HebrewSmallFont, RIGHT, 470, SPAN - 110, 24, 470);
}

static void knesset(const ThenHere::Report &r, int currentYear) {
  char text[80];
  snprintf(text, sizeof(text), "פורסם בספר החוקים ב-%s", r.day[0] ? r.day : "יום זה");
  lines(text, HebrewSmallFont, RIGHT, TOP, SPAN, 26);
  const int left = yearBadge(r.lawYear[0], currentYear, TOP + 38);
  if (r.knesset) snprintf(text, sizeof(text), "הכנסת ה-%u", r.knesset);
  else snprintf(text, sizeof(text), "ימי המנדט");
  lines(text, HebrewSmallFont, left - 10, TOP + 38, left - 10 - COLUMN, 26, BOTTOM);
  int y = lines(r.lawLead, HebrewSansFont, RIGHT, TOP + 76, SPAN, 30, 360);
  if (r.law[0][0]) {
    canvas.drawFastHLine(COLUMN, y - 14, SPAN, 0);
    y = lines("עוד חוקים שפורסמו ביום זה:", HebrewSmallFont, RIGHT, y + 10, SPAN, 26);
    yearRows(r.lawYear, r.law, y, 440);
  }
  canvas.drawFastHLine(COLUMN, 449, SPAN, 0);
  lines("מקור: מאגר החקיקה הלאומי, הכנסת", HebrewSmallFont, RIGHT, 470, SPAN, 24, 470);
}

static void photo(const ThenHere::Report &r, const uint8_t *bitmap) {
  constexpr int top = 146;
  canvas.drawRect(COLUMN - 1, top - 1, ThenHere::PHOTO_WIDTH + 2, ThenHere::PHOTO_HEIGHT + 2, 0);
  canvas.drawBitmap(COLUMN, top, bitmap, ThenHere::PHOTO_WIDTH, ThenHere::PHOTO_HEIGHT, 0, 1);
  lines(r.caption, HebrewSmallFont, RIGHT, top + ThenHere::PHOTO_HEIGHT + 28, SPAN,
                      24, 446);
  if (r.credit[0]) lines(r.credit, HebrewSmallFont, RIGHT, 470, SPAN, 24, 470);
}

static const char *const TABS[] = {"העיתון", "ויקיפדיה", "הכנסת", "תצלום"};

static void footer(const ThenHere::Report &r, const Section *list, uint8_t count,
                   uint8_t shown, int64_t now) {
  canvas.drawFastHLine(LEFT, 484, RIGHT - LEFT, 0);
  int x = RIGHT;
  canvas.setFont(&HebrewSmallFont);
  for (uint8_t i = 0; i < count && count > 1; ++i) {
    char visual[65];
    if (!Hebrew::toVisual(TABS[static_cast<uint8_t>(list[i])], visual, sizeof(visual))) continue;
    const int w = width(visual) + 16;
    if (i == shown) {
      canvas.fillRect(x - w, 492, w, 28, 0);
      canvas.setTextColor(1);
    }
    right(x - 8, 513, visual);
    canvas.setTextColor(0);
    x -= w + 8;
  }
  const char *note = !ThenHere::current(r, now) ? "גיליון שמור"
                     : r.fallback && list[shown] == Section::Newspaper ? "מגיליון קודם"
                                                                       : nullptr;
  if (note) {
    char visual[65];
    if (Hebrew::toVisual(note, visual, sizeof(visual))) {
      canvas.setCursor(LEFT, 513);
      canvas.print(visual);
    }
  }
}

static void masthead(int64_t day) {
  char visual[65];
  canvas.setFont(&HebrewMastheadFont);
  if (Hebrew::toVisual("עיתון אז וכאן", visual, sizeof(visual))) {
    canvas.setCursor(396 - width(visual) / 2, 108);
    canvas.print(visual);
  }
  if (day >= 0) {
    static const char *const DAYS[] = {"יום ראשון", "יום שני", "יום שלישי", "יום רביעי",
                                       "יום חמישי", "יום שישי", "שבת"};
    lines(DAYS[Schedule::floorMod(day + 4, 7)], HebrewSmallFont, RIGHT, 100, 150, 24, 100);
    const time_t at = static_cast<time_t>(day * 86400);
    struct tm date;
    gmtime_r(&at, &date);
    char text[24];
    strftime(text, sizeof(text), "%d %b %Y", &date);
    drawText(text[0] == '0' ? text + 1 : text, LEFT, 100, &FreeSans9pt7b);
  }
  canvas.drawFastHLine(LEFT, 120, RIGHT - LEFT, 0);
  canvas.drawFastHLine(LEFT, 123, RIGHT - LEFT, 0);
}

void draw(const Dashboard &data, const uint8_t *photoBitmap, uint8_t page, int64_t now) {
  const ThenHere::Report &r = data.thenHere;
  const int offset = now ? DeviceProfile::ZONE.offset(now) : 0;
  // The paper's date is the digest's Israel day (its midday), so a saved
  // edition keeps its own date and a wrong clock can't change the years.
  const int64_t noon = r.from ? r.from + 12 * 3600 : now;
  const int64_t day = noon ? Schedule::floorDiv(Schedule::localMinute(
                                 noon, DeviceProfile::ZONE.offset(noon)), 1440) : -1;
  canvas.setTextColor(0);
  masthead(day);
  Section list[ThenHere::SECTIONS];
  const uint8_t count = ThenHere::sections(r, photoBitmap != nullptr, list);
  if (!count) {
    lines(!r.from || (now && !ThenHere::current(r, now)) ? "ממתינים לגיליון מהארכיון"
                                                          : "אין גיליון בלוח ליום זה",
          HebrewSansFont, RIGHT, 190, 700, 34);
    return;
  }
  canvas.drawFastVLine(346, 140, BOTTOM - 140, 0);
  andToday(data);
  const int minute = now ? static_cast<int>(Schedule::floorMod(
                               Schedule::localMinute(now, offset), 1440)) : 0;
  const uint8_t shown = (ThenHere::slot(minute, count) + page) % count;
  int currentYear = 0;
  if (day >= 0) {
    const time_t at = static_cast<time_t>(day * 86400);
    struct tm date;
    gmtime_r(&at, &date);
    currentYear = date.tm_year + 1900;
  }
  canvas.setTextColor(0);
  switch (list[shown]) {
    case Section::Newspaper: newspaper(r, currentYear); break;
    case Section::Wikipedia: wikipedia(r, currentYear); break;
    case Section::Knesset: knesset(r, currentYear); break;
    default: photo(r, photoBitmap); break;
  }
  footer(r, list, count, shown, now);
}
}
