#include "trends_view.h"

#include <stdio.h>
#include <string.h>
#include "hebrew_font.h"
#include "hebrew_text.h"

// Each country column shows three Google searches. The top one is large, with
// an icon row (guessed kind, searches, age) and its lead news headline. The
// second and third sit side by side below a rule, each in a half-width cell
// (the second on the reading side: left for US, right for Israel). The Bluesky
// topic stays in the report but is not drawn.
namespace TrendsView {
namespace {
constexpr int16_t LEFT = 28, RIGHT = 764, MID = 396, GUTTER = 24;
constexpr int16_t ROOM = MID - GUTTER - LEFT;
constexpr int16_t TOP_Y = 140, TOP_LINE = 44, META_GAP = 34;
// Headlines use FreeSans12; HebrewSans glyphs are taller, so Hebrew gets more room.
constexpr int16_t NEWS_GAP = 30, NEWS_LINE = 25, HEBREW_GAP = 32, HEBREW_LINE = 28;
constexpr int16_t RULE_Y = 318, CELL_GAP = 24, CELL = (ROOM - CELL_GAP) / 2;
constexpr int16_t CELL_TITLE = 36, CELL_TITLE_LINE = 28, CELL_META = 31, CELL_AGE = 28;
constexpr int16_t ICON = 22;

enum class Align : uint8_t { Left, Right, Center };

int16_t width(Adafruit_GFX &g, const GFXfont *font, const char *value, uint8_t size = 1) {
  int16_t x1, y1;
  uint16_t w, h;
  g.setFont(font);
  g.setTextSize(size);
  g.getTextBounds(value, 0, 0, &x1, &y1, &w, &h);
  return static_cast<int16_t>(w);
}

void text(Adafruit_GFX &g, const GFXfont *font, int16_t x, int16_t y,
          const char *value, Align align = Align::Left, uint16_t color = 0,
          uint8_t size = 1) {
  int16_t w = width(g, font, value, size);
  if (align == Align::Right) x -= w;
  else if (align == Align::Center) x -= w / 2;
  g.setTextSize(size);
  g.setTextColor(color);
  g.setCursor(x, y);
  g.print(value);
}

bool hebrew(const char *value) {
  for (const uint8_t *p = reinterpret_cast<const uint8_t *>(value); *p; p++)
    if (*p >= 0xD6 && *p <= 0xD7 && p[1]) return true;
  return false;
}

// "5,000+" with thousands separators.
void countText(uint32_t count, char *out, size_t size) {
  char digits[12];
  snprintf(digits, sizeof(digits), "%lu", static_cast<unsigned long>(count));
  const size_t length = strlen(digits);
  size_t n = 0;
  for (size_t i = 0; i < length && n + 2 < size; i++) {
    if (i && (length - i) % 3 == 0) out[n++] = ',';
    out[n++] = digits[i];
  }
  if (n + 1 < size) out[n++] = '+';
  out[n] = '\0';
}

void ageText(int64_t now, int64_t started, char *out, size_t size) {
  const int64_t hours = now > started ? (now - started) / 3600 : 0;
  if (hours < 1) snprintf(out, size, "now");
  else if (hours < 48) snprintf(out, size, "%d h ago", static_cast<int>(hours));
  else snprintf(out, size, "%d d ago", static_cast<int>(hours / 24));
}

// Width of a line in `font`, or in HebrewSans when it contains Hebrew.
int16_t lineWidth(Adafruit_GFX &g, const Fonts &fonts, const GFXfont *font,
                  const char *value, uint8_t hebrewSize = 1) {
  if (!hebrew(value)) return width(g, font, value);
  char visual[128];
  return Hebrew::toVisual(value, visual, sizeof(visual)) ?
      width(g, fonts.hebrew, visual, hebrewSize) : INT16_MAX;
}

// Hebrew lines are always right-aligned to the column's right edge.
void lineText(Adafruit_GFX &g, const Fonts &fonts, const GFXfont *font,
              const char *value, int16_t left, int16_t right, int16_t y,
              bool alignRight, uint8_t hebrewSize = 1) {
  if (!hebrew(value)) {
    text(g, font, alignRight ? right : left, y, value,
         alignRight ? Align::Right : Align::Left);
    return;
  }
  char visual[128];
  if (Hebrew::toVisual(value, visual, sizeof(visual)))
    text(g, fonts.hebrew, right, y, visual, Align::Right, 0, hebrewSize);
}

// Word-wraps up to maxLines lines of `room` width and returns the last baseline.
// A non-Hebrew last line ends in "..." when text remains.
int16_t paragraph(Adafruit_GFX &g, const Fonts &fonts, const GFXfont *font,
                  const char *value, int16_t left, int16_t y, int16_t lineHeight,
                  uint8_t maxLines, bool alignRight, uint8_t hebrewSize = 1,
                  int16_t room = ROOM) {
  const int16_t right = left + room;
  char buffer[Trends::NEWS];
  snprintf(buffer, sizeof(buffer), "%s", value);
  char *start = buffer;
  while (*start == ' ') start++;
  int16_t last = y;
  for (uint8_t line = 0; *start && line < maxLines; line++) {
    char *end = nullptr;
    for (char *p = start;; p++) {
      if (*p != ' ' && *p != '\0') continue;
      const char saved = *p;
      *p = '\0';
      const bool fits = lineWidth(g, fonts, font, start, hebrewSize) <= room;
      *p = saved;
      if (!fits) break;
      end = p;
      if (!saved) break;
    }
    if (!end) {
      // One word wider than the column: cut it at a character boundary.
      end = start;
      while (*end) {
        char *next = end + 1;
        while ((*next & 0xC0) == 0x80) next++;
        const char saved = *next;
        *next = '\0';
        const bool fits = lineWidth(g, fonts, font, start, hebrewSize) <= room;
        *next = saved;
        if (!fits) break;
        end = next;
      }
      if (end == start) do { end++; } while ((*end & 0xC0) == 0x80);
    }
    char *rest = end;
    while (*rest == ' ') rest++;
    if (line + 1 == maxLines && *rest && !hebrew(start)) {
      *end = '\0';
      char shown[Trends::NEWS + 4];
      size_t length = strlen(start);
      do {
        snprintf(shown, sizeof(shown), "%.*s...", static_cast<int>(length), start);
      } while (width(g, font, shown) > room && length-- > 0);
      lineText(g, fonts, font, shown, left, right, y, alignRight);
      return y;
    }
    const char saved = *end;
    *end = '\0';
    lineText(g, fonts, font, start, left, right, y, alignRight, hebrewSize);
    *end = saved;
    last = y;
    y += lineHeight;
    start = rest;
  }
  return last;
}

// A title on up to maxLines lines: `preferred`, else `fallback`, else
// `fallback` truncated. Hebrew uses one line at hebrewSize, or size 1.
int16_t title(Adafruit_GFX &g, const Fonts &fonts, const char *value, int16_t left,
              int16_t y, bool right, uint8_t maxLines, const GFXfont *preferred,
              int16_t preferredLine, const GFXfont *fallback, int16_t fallbackLine,
              uint8_t hebrewSize, int16_t room = ROOM) {
  if (hebrew(value)) {
    const uint8_t size =
        lineWidth(g, fonts, preferred, value, hebrewSize) <= room ? hebrewSize : 1;
    return paragraph(g, fonts, preferred, value, left, y, 0, 1, right, size, room);
  }
  // Count the lines `preferred` needs by measuring whole words.
  auto lines = [&](const GFXfont *font) {
    char buffer[Trends::SEARCH];
    snprintf(buffer, sizeof(buffer), "%s", value);
    uint8_t count = 0;
    char *start = buffer;
    while (*start) {
      char *end = nullptr;
      for (char *p = start;; p++) {
        if (*p != ' ' && *p != '\0') continue;
        const char saved = *p;
        *p = '\0';
        const bool fits = width(g, font, start) <= room;
        *p = saved;
        if (!fits) break;
        end = p;
        if (!saved) break;
      }
      if (!end) return static_cast<uint8_t>(UINT8_MAX);
      count++;
      start = end;
      while (*start == ' ') start++;
    }
    return count;
  };
  if (lines(preferred) <= maxLines)
    return paragraph(g, fonts, preferred, value, left, y, preferredLine, maxLines, right,
                     1, room);
  return paragraph(g, fonts, fallback, value, left, y, fallbackLine, maxLines, right, 1, room);
}

// Icons are ICON (22) px squares drawn with 2 px strokes for the e-ink panel.
void searchIcon(Adafruit_GFX &g, int16_t x, int16_t y) {
  for (int16_t r = 6; r <= 8; r++) g.drawCircle(x + 8, y + 8, r, 0);
  for (int16_t d = 0; d < 4; d++) g.drawLine(x + 13 + d, y + 14, x + 19 + d, y + 20, 0);
}

void clockIcon(Adafruit_GFX &g, int16_t x, int16_t y) {
  g.drawCircle(x + 11, y + 11, 10, 0);
  g.drawCircle(x + 11, y + 11, 9, 0);
  g.fillRect(x + 10, y + 5, 2, 7, 0);
  g.fillRect(x + 10, y + 10, 6, 2, 0);
}

void kindIcon(Adafruit_GFX &g, Trends::Kind kind, int16_t x, int16_t y) {
  switch (kind) {
    case Trends::Kind::Sport:
      // A trophy.
      g.fillRect(x + 5, y + 1, 13, 7, 0);
      g.fillCircle(x + 11, y + 8, 6, 0);
      for (int16_t r = 3; r <= 4; r++) {
        g.drawCircleHelper(x + 5, y + 5, r, 0x1 | 0x8, 0);
        g.drawCircleHelper(x + 17, y + 5, r, 0x2 | 0x4, 0);
      }
      g.fillRect(x + 9, y + 14, 5, 4, 0);
      g.fillRect(x + 5, y + 18, 13, 4, 0);
      return;
    case Trends::Kind::Screen:
      g.drawRect(x, y + 6, 22, 16, 0);
      g.drawRect(x + 1, y + 7, 20, 14, 0);
      for (int16_t d = 0; d < 2; d++) {
        g.drawLine(x + 5 + d, y, x + 10 + d, y + 6, 0);
        g.drawLine(x + 16 + d, y, x + 11 + d, y + 6, 0);
      }
      return;
    case Trends::Kind::Weather:
      g.fillCircle(x + 7, y + 14, 6, 0);
      g.fillCircle(x + 13, y + 10, 8, 0);
      g.fillRect(x + 4, y + 14, 17, 7, 0);
      return;
    case Trends::Kind::Transit:
      g.drawRoundRect(x + 2, y, 18, 18, 4, 0);
      g.drawRoundRect(x + 3, y + 1, 16, 16, 3, 0);
      g.fillRect(x + 3, y + 9, 16, 2, 0);
      g.fillCircle(x + 6, y + 19, 2, 0);
      g.fillCircle(x + 16, y + 19, 2, 0);
      return;
    default:
      return;
  }
}

enum class Parts : uint8_t { All, Count, Age };

// Icon row aligned to the edge of a `room`-wide area: [kind] [magnifier] count
// and/or [clock] age. Returns false when there was nothing to draw.
bool meta(Adafruit_GFX &g, const Fonts &fonts, const Trends::Search &search,
          int16_t left, int16_t baseline, bool right, int64_t now,
          Parts parts = Parts::All, int16_t room = ROOM) {
  char count[16], age[16] = {};
  countText(search.traffic, count, sizeof(count));
  const bool showCount = parts != Parts::Age;
  const bool showKind = showCount && search.kind != Trends::Kind::None;
  const bool showAge = parts != Parts::Count && now > 0 && search.started > 0;
  if (!showCount && !showAge) return false;
  if (showAge) ageText(now, search.started, age, sizeof(age));
  const int16_t gap = 14, iconGap = ICON + 6;
  int16_t total = 0;
  if (showKind) total += ICON + gap;
  if (showCount) total += iconGap + width(g, fonts.text, count);
  if (showCount && showAge) total += gap;
  if (showAge) total += iconGap + width(g, fonts.text, age);
  int16_t x = right ? left + room - total : left;
  // Centre the icons on the 12 pt lowercase height.
  const int16_t iconTop = baseline - 17;
  if (showKind) {
    kindIcon(g, search.kind, x, iconTop);
    x += ICON + gap;
  }
  if (showCount) {
    searchIcon(g, x, iconTop);
    x += iconGap;
    text(g, fonts.text, x, baseline, count);
    x += width(g, fonts.text, count) + gap;
  }
  if (showAge) {
    clockIcon(g, x, iconTop);
    text(g, fonts.text, x + iconGap, baseline, age);
  }
  return true;
}

// #2 or #3 in a half-width cell: title on up to two lines, then searches, then age.
void cell(Adafruit_GFX &g, const Fonts &fonts, const Trends::Search &search,
          int16_t left, bool right, int64_t now) {
  if (!search.title[0]) return;
  int16_t y = title(g, fonts, search.title, left, RULE_Y + CELL_TITLE, right, 2,
                    fonts.heading, CELL_TITLE_LINE, fonts.bold, 24, 1, CELL);
  y += CELL_META;
  meta(g, fonts, search, left, y, right, now, Parts::Count, CELL);
  meta(g, fonts, search, left, y + CELL_AGE, right, now, Parts::Age, CELL);
}

void column(Adafruit_GFX &g, const Fonts &fonts, bool right, const Trends::Region &region,
            const char *empty, int64_t now) {
  const int16_t left = right ? MID + GUTTER : LEFT;
  const Trends::Search &top = region.searches[0];
  if (!top.title[0]) {
    text(g, fonts.text, right ? RIGHT : LEFT, TOP_Y, empty,
         right ? Align::Right : Align::Left);
    return;
  }
  int16_t y = title(g, fonts, top.title, left, TOP_Y, right, 2, fonts.large, TOP_LINE,
                    fonts.heading, 34, 2);
  y += META_GAP;
  meta(g, fonts, top, left, y, right, now);
  if (region.news[0]) {
    const bool hebrewNews = hebrew(region.news);
    const int16_t line = hebrewNews ? HEBREW_LINE : NEWS_LINE;
    y = paragraph(g, fonts, fonts.text, region.news, left,
                  y + (hebrewNews ? HEBREW_GAP : NEWS_GAP), line, 2, right);
    if (region.source[0])
      paragraph(g, fonts, fonts.bold, region.source, left, y + line, line, 1, right);
  }
  if (!region.searches[1].title[0] && !region.searches[2].title[0]) return;
  g.drawFastHLine(left, RULE_Y, ROOM, 0);
  // Reading order: #2 sits on the left for US and on the right for Israel.
  const int16_t first = right ? left + ROOM - CELL : left;
  const int16_t second = right ? left : left + ROOM - CELL;
  cell(g, fonts, region.searches[1], first, right, now);
  cell(g, fonts, region.searches[2], second, right, now);
}
}  // namespace

void draw(Adafruit_GFX &g, const Trends::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now) {
  g.setTextWrap(false);
  text(g, fonts.bold, LEFT, 85, "Google US");
  text(g, fonts.bold, RIGHT, 85, "Google Israel", Align::Right);
  if (!report.available) {
    const char *headline, *hint;
    Trends::problemText(problem, headline, hint);
    text(g, fonts.heading, MID, 270, headline, Align::Center);
    text(g, fonts.text, MID, 305, hint, Align::Center);
    return;
  }
  const bool old = now > 0 && Trends::stale(now, report);
  g.drawFastVLine(MID, 72, old ? 410 : 433, 0);
  column(g, fonts, false, report.us, "No supported US search", now);
  column(g, fonts, true, report.il, "No supported Israel search", now);
  if (old) text(g, fonts.bold, MID, 500, "Old data", Align::Center);
}
}  // namespace TrendsView