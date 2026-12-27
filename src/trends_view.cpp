#include "trends_view.h"

#include <stdio.h>
#include <string.h>
#include "hebrew_font.h"
#include "hebrew_text.h"

// Layout C: each country column shows its top search large and the runner-up
// smaller below a rule. The Bluesky topic stays in the report but is not drawn.
namespace TrendsView {
namespace {
constexpr int16_t LEFT = 28, RIGHT = 764, MID = 396, GUTTER = 24;
constexpr int16_t ROOM = MID - GUTTER - LEFT;
constexpr int16_t TOP_Y = 140, TOP_LINE = 44;
constexpr int16_t RULE_Y = 318, SECOND_Y = 360, SECOND_LINE = 32;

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

void trafficText(uint32_t count, char *out, size_t size) {
  if (count >= 1000)
    snprintf(out, size, "%lu,%03lu+ searches",
             static_cast<unsigned long>(count / 1000),
             static_cast<unsigned long>(count % 1000));
  else
    snprintf(out, size, "%lu+ searches", static_cast<unsigned long>(count));
}

// One line at `edge`: Hebrew at up to hebrewSize, otherwise `font` with an
// ellipsis when it is too wide.
void singleLine(Adafruit_GFX &g, const Fonts &fonts, const GFXfont *font,
                const char *value, int16_t edge, int16_t y, bool right,
                uint8_t hebrewSize) {
  char display[Trends::SEARCH + 8];
  if (hebrew(value)) {
    if (!Hebrew::toVisual(value, display, sizeof(display))) return;
    // Hebrew reads right to left, so it is right-aligned in either column.
    const int16_t rightEdge = right ? edge : edge + ROOM;
    for (uint8_t size = hebrewSize; size >= 1; size--) {
      if (size == 1 || width(g, fonts.hebrew, display, size) <= ROOM) {
        text(g, fonts.hebrew, rightEdge, y, display, Align::Right, 0, size);
        return;
      }
    }
    return;
  }
  snprintf(display, sizeof(display), "%s", value);
  if (width(g, font, display) > ROOM) {
    size_t length = strlen(display);
    while (length > 0) {
      display[--length] = '\0';
      char candidate[Trends::SEARCH + 8];
      snprintf(candidate, sizeof(candidate), "%s...", display);
      if (width(g, font, candidate) <= ROOM) {
        snprintf(display, sizeof(display), "%s", candidate);
        break;
      }
    }
  }
  text(g, font, edge, y, display, right ? Align::Right : Align::Left);
}

// Greedy word wrap of ASCII text; 0 when it needs more than maxLines or a
// single word is too wide.
uint8_t wrapLines(Adafruit_GFX &g, const GFXfont *font, const char *value,
                  uint8_t maxLines, char lines[][Trends::SEARCH]) {
  const char *start = value;
  uint8_t count = 0;
  while (*start == ' ') start++;
  while (*start) {
    if (count == maxLines) return 0;
    char *line = lines[count];
    size_t best = 0;
    const size_t length = strlen(start);
    for (size_t i = 1; i <= length && i < Trends::SEARCH; i++) {
      if (start[i] != ' ' && start[i] != '\0') continue;
      memcpy(line, start, i);
      line[i] = '\0';
      if (width(g, font, line) > ROOM) break;
      best = i;
    }
    if (!best) return 0;
    line[best] = '\0';
    memcpy(line, start, best);
    start += best;
    while (*start == ' ') start++;
    count++;
  }
  return count;
}

// Draws a title in up to two lines and returns the last baseline.
int16_t title(Adafruit_GFX &g, const Fonts &fonts, const char *value, int16_t edge,
              int16_t y, bool right, const GFXfont *preferred, int16_t preferredLine,
              const GFXfont *fallback, int16_t fallbackLine, uint8_t hebrewSize) {
  if (hebrew(value)) {
    singleLine(g, fonts, preferred, value, edge, y, right, hebrewSize);
    return y;
  }
  char lines[2][Trends::SEARCH];
  const GFXfont *font = preferred;
  int16_t lineHeight = preferredLine;
  uint8_t count = wrapLines(g, font, value, 2, lines);
  if (!count) {
    font = fallback;
    lineHeight = fallbackLine;
    count = wrapLines(g, font, value, 2, lines);
  }
  if (!count) {
    singleLine(g, fonts, fallback, value, edge, y, right, hebrewSize);
    return y;
  }
  for (uint8_t i = 0; i < count; i++)
    text(g, font, edge, y + i * lineHeight, lines[i], right ? Align::Right : Align::Left);
  return y + (count - 1) * lineHeight;
}

void column(Adafruit_GFX &g, const Fonts &fonts, bool right, const char *top,
            uint32_t topTraffic, const char *second, uint32_t secondTraffic,
            const char *empty) {
  const int16_t edge = right ? RIGHT : LEFT;
  const Align align = right ? Align::Right : Align::Left;
  char traffic[32];
  if (!top[0]) {
    text(g, fonts.text, edge, TOP_Y, empty, align);
    return;
  }
  int16_t y = title(g, fonts, top, edge, TOP_Y, right, fonts.large, TOP_LINE,
                    fonts.heading, 34, 2);
  trafficText(topTraffic, traffic, sizeof(traffic));
  text(g, fonts.text, edge, y + 40, traffic, align);

  if (!second[0]) return;
  const int16_t ruleX = right ? MID + GUTTER : LEFT;
  g.drawFastHLine(ruleX, RULE_Y, ROOM, 0);
  y = title(g, fonts, second, edge, SECOND_Y, right, fonts.heading, SECOND_LINE,
            fonts.bold, 26, 1);
  trafficText(secondTraffic, traffic, sizeof(traffic));
  text(g, fonts.text, edge, y + 34, traffic, align);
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
  g.drawFastVLine(MID, 72, old ? 395 : 433, 0);
  column(g, fonts, false, report.us, report.usTraffic, report.us2, report.us2Traffic,
         "No supported US search");
  column(g, fonts, true, report.il, report.ilTraffic, report.il2, report.il2Traffic,
         "No supported Israel search");
  if (old) text(g, fonts.bold, MID, 500, "Old data", Align::Center);
}
}  // namespace TrendsView
