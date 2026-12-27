#include "trends_view.h"

#include <stdio.h>
#include <string.h>
#include "hebrew_font.h"
#include "hebrew_text.h"

namespace TrendsView {
namespace {
constexpr int16_t LEFT = 28, RIGHT = 764, MID = 396;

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

void fitted(Adafruit_GFX &g, const GFXfont *preferred, const GFXfont *fallback,
            const char *value, int16_t x, int16_t y, int16_t room, bool right,
            const Fonts &fonts, bool isHebrew = false) {
  char display[Trends::SEARCH + 8];
  if (isHebrew) {
    if (!Hebrew::toVisual(value, display, sizeof(display))) return;
    const int16_t edge = right ? x : x + room;
    const uint8_t preferredSize = 2;
    if (width(g, fonts.hebrew, display, preferredSize) <= room) {
      text(g, fonts.hebrew, edge, y, display, Align::Right, 0, preferredSize);
      return;
    }
    if (width(g, fonts.hebrew, display) <= room) {
      text(g, fonts.hebrew, edge, y, display, Align::Right);
      return;
    }
    preferred = fallback = fonts.hebrew;
  } else {
    snprintf(display, sizeof(display), "%s", value);
  }
  const bool usePreferred = width(g, preferred, display) <= room;
  const GFXfont *font = usePreferred ? preferred : fallback;
  if (width(g, font, display) > room) {
    size_t length = strlen(display);
    while (length > 0) {
      display[--length] = '\0';
      char candidate[Trends::SEARCH + 8];
      snprintf(candidate, sizeof(candidate), "%s...", display);
      if (width(g, font, candidate) <= room) {
        snprintf(display, sizeof(display), "%s", candidate);
        break;
      }
    }
  }
  const bool rightAlign = isHebrew || right;
  const int16_t edge = isHebrew && !right ? x + room : x;
  text(g, font, rightAlign ? edge : x, y, display,
       rightAlign ? Align::Right : Align::Left);
}

int16_t contentWidth(Adafruit_GFX &g, const Fonts &fonts, const char *value) {
  if (!hebrew(value)) return width(g, fonts.text, value);
  char visual[128];
  return Hebrew::toVisual(value, visual, sizeof(visual)) ?
      width(g, fonts.hebrew, visual) : INT16_MAX;
}

void contentText(Adafruit_GFX &g, const Fonts &fonts, const char *value,
                int16_t x, int16_t right, int16_t y) {
  if (!hebrew(value)) {
    text(g, fonts.text, x, y, value);
    return;
  }
  char visual[128];
  if (Hebrew::toVisual(value, visual, sizeof(visual)))
    text(g, fonts.hebrew, right, y, visual, Align::Right);
}

void wrap(Adafruit_GFX &g, const Fonts &fonts, const char *value,
          int16_t x, int16_t right, int16_t y, int16_t room,
          int16_t lineHeight, uint8_t maxLines) {
  char line[Trends::DESCRIPTION];
  snprintf(line, sizeof(line), "%s", value);
  char *start = line;
  uint8_t lines = 0;
  while (*start && lines < maxLines) {
    char *end = start;
    char *lastSpace = nullptr;
    while (*end) {
      if (*end == ' ') lastSpace = end;
      char *next = end + 1;
      while ((*next & 0xC0) == 0x80) next++;
      char saved = *next;
      *next = '\0';
      const bool fits = contentWidth(g, fonts, start) <= room;
      *next = saved;
      if (!fits) break;
      end = next;
    }
    if (*end && lastSpace && lastSpace >= start) {
      *lastSpace = '\0';
      contentText(g, fonts, start, x, right, y);
      start = lastSpace + 1;
    } else {
      if (*end) {
        if (end == start) {
          do { end++; } while ((*end & 0xC0) == 0x80);
        }
        const char saved = *end;
        *end = '\0';
        contentText(g, fonts, start, x, right, y);
        *end = saved;
        start = end;
      } else {
        contentText(g, fonts, start, x, right, y);
        start += strlen(start);
      }
    }
    while (*start == ' ') start++;
    y += lineHeight;
    lines++;
  }
}
}  // namespace

void draw(Adafruit_GFX &g, const Trends::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now) {
  g.setTextWrap(false);
  g.drawFastVLine(MID, 72, 175, 0);
  text(g, fonts.bold, LEFT, 85, "Google US");
  text(g, fonts.bold, RIGHT, 85, "Google Israel", Align::Right);
  if (!report.available) {
    const char *headline, *hint;
    Trends::problemText(problem, headline, hint);
    text(g, fonts.heading, MID, 170, headline, Align::Center);
    text(g, fonts.text, MID, 205, hint, Align::Center);
  } else {
    if (report.us[0]) {
      fitted(g, fonts.large, fonts.heading, report.us, LEFT, 135, MID - 20 - LEFT,
             false, fonts, hebrew(report.us));
      char traffic[32];
      trafficText(report.usTraffic, traffic, sizeof(traffic));
      text(g, fonts.text, LEFT, 219, traffic);
    } else {
      text(g, fonts.text, LEFT, 145, "No supported US search");
    }
    if (report.il[0]) {
      fitted(g, fonts.large, fonts.heading, report.il, RIGHT, 135,
             RIGHT - (MID + 20), true, fonts, hebrew(report.il));
      char traffic[32];
      trafficText(report.ilTraffic, traffic, sizeof(traffic));
      text(g, fonts.text, RIGHT, 219, traffic, Align::Right);
    } else {
      text(g, fonts.text, RIGHT, 145, "No supported Israel search", Align::Right);
    }
  }
  g.drawFastHLine(LEFT, 255, RIGHT - LEFT, 0);

  const bool old = report.available && now > 0 && Trends::stale(now, report);
  g.fillRect(LEFT, 271, RIGHT - LEFT, 45, 0);
  text(g, fonts.bold, LEFT + 20, 294, "Bluesky", Align::Left, 1);
  if (report.category[0] && !old) {
    char label[32];
    snprintf(label, sizeof(label), "Trending / %s", report.category);
    text(g, fonts.text, RIGHT - 20, 294, label, Align::Right, 1);
  }
  if (old) text(g, fonts.bold, RIGHT - 20, 294, "Old data", Align::Right, 1);
  g.drawRect(LEFT, 271, RIGHT - LEFT, 234, 0);

  if (!report.available) return;
  if (!report.topic[0]) {
    text(g, fonts.heading, MID, 382, "No matching Bluesky trend", Align::Center);
    text(g, fonts.text, MID, 423, "Waiting for a trending culture, science-tech or other topic.",
         Align::Center);
    return;
  }
  const bool rightToLeft = hebrew(report.topic);
  fitted(g, fonts.heading, fonts.bold, report.topic,
         rightToLeft ? RIGHT - 20 : LEFT + 20, 363, RIGHT - LEFT - 40,
         rightToLeft, fonts, rightToLeft);
  wrap(g, fonts, report.description, LEFT + 20, RIGHT - 20, 423,
       RIGHT - LEFT - 40, 31, 2);
}
}  // namespace TrendsView
