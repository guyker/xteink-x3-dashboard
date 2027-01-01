// Markets brief: an edition line, the headline and four bullets in a frame,
// then five number tiles with sparklines (layout A).
#include "markets_view.h"
#include "schedule.h"
#include "device_profile_generated.h"
#include "fonts.h"

#include <stdio.h>
#include <string.h>

namespace MarketsView {
namespace {
constexpr int LEFT = 28, RIGHT = 764;
constexpr int BRIEF_TOP = 60, BRIEF_BOTTOM = 330;
constexpr int TILE_TOP = 340, TILE_HEIGHT = 148, TILE_WIDTH = 140, TILE_GAP = 9;
constexpr int TEXT_X = 132, BADGE_WIDTH = 80;

int width(Adafruit_GFX &g, const char *s, const GFXfont &font) {
  int16_t left, top;
  uint16_t w, h;
  g.setFont(&font);
  g.setTextSize(1);
  g.getTextBounds(s, 0, 0, &left, &top, &w, &h);
  return left + w;
}

int text(Adafruit_GFX &g, const char *s, int x, int y, const GFXfont &font,
         bool right = false, uint16_t color = 0) {
  if (right) x -= width(g, s, font);
  g.setFont(&font);
  g.setTextSize(1);
  g.setTextColor(color);
  g.setCursor(x, y);
  g.print(s);
  return g.getCursorX();
}

// Cut to `room` pixels with "..." if needed.
void ellipsis(Adafruit_GFX &g, const char *s, int x, int y, int room, const GFXfont &font) {
  char line[Markets::BULLET + 4];
  snprintf(line, sizeof(line), "%s", s);
  size_t n = strlen(line);
  while (n && width(g, line, font) > room) memcpy(line + --n, "...", 4);
  text(g, line, x, y, font);
}

// Index of the last space where `s` can break so the first part fits; 0 if none.
size_t split(Adafruit_GFX &g, const char *s, int room, const GFXfont &font) {
  char line[Markets::BULLET];
  snprintf(line, sizeof(line), "%s", s);
  for (size_t at = strlen(line); at; --at) {
    if (line[at] != ' ' && line[at] != '\0') continue;
    line[at] = '\0';
    if (width(g, line, font) <= room) return at;
  }
  return 0;
}

int badge(Adafruit_GFX &g, const char *label, int x, int y, bool filled, int minWidth = 0) {
  const int w = width(g, label, FreeSansBold9pt7b) + 14;
  const int boxWidth = w > minWidth ? w : minWidth;
  if (filled) g.fillRoundRect(x, y, boxWidth, 24, 4, 0);
  else g.drawRoundRect(x, y, boxWidth, 24, 4, 0);
  text(g, label, x + (boxWidth - w) / 2 + 7, y + 17, FreeSansBold9pt7b, false, filled ? 1 : 0);
  return x + boxWidth;
}

const char *category(Markets::Category value) {
  static const char *const labels[] = {"", "RATES", "ILS", "OIL", "METALS", "FED", "BOI",
                                       "NEXT", "CRYPTO", "ECON", "RISK", "FX"};
  return labels[static_cast<uint8_t>(value)];
}

const char *edition(Markets::Edition value) {
  static const char *const names[] = {"Morning brief", "Afternoon brief", "Evening brief",
                                      "Week ahead"};
  return names[static_cast<uint8_t>(value)];
}

void headline(Adafruit_GFX &g, const char *s) {
  const int room = RIGHT - 12 - (LEFT + 12);
  if (width(g, s, FreeSansBold18pt7b) <= room) text(g, s, LEFT + 12, 128, FreeSansBold18pt7b);
  else ellipsis(g, s, LEFT + 12, 126, room, FreeSansBold12pt7b);
}

// One line in 12 pt, else two lines in 9 pt, the second cut if needed.
void bullet(Adafruit_GFX &g, const Markets::Bullet &item, int top) {
  if (!item.text[0]) return;
  if (item.category != Markets::Category::None)
    badge(g, category(item.category), LEFT + 12, top + 10, true, BADGE_WIDTH);
  const bool next = item.category == Markets::Category::Next;
  const GFXfont &large = next ? FreeSansBold12pt7b : FreeSans12pt7b;
  const GFXfont &small = next ? FreeSansBold9pt7b : FreeSans9pt7b;
  const int room = RIGHT - 12 - TEXT_X;
  if (width(g, item.text, large) <= room) {
    text(g, item.text, TEXT_X, top + 30, large);
    return;
  }
  const size_t at = split(g, item.text, room, small);
  if (!at) {
    ellipsis(g, item.text, TEXT_X, top + 30, room, small);
    return;
  }
  char first[Markets::BULLET];
  snprintf(first, sizeof(first), "%.*s", static_cast<int>(at), item.text);
  text(g, first, TEXT_X, top + 20, small);
  ellipsis(g, item.text + at + 1, TEXT_X, top + 40, room, small);
}

void sparkline(Adafruit_GFX &g, const Markets::Tile &tile, int x, int top) {
  constexpr int SPAN = TILE_WIDTH - 26, HEIGHT = 46;
  if (tile.points < 2) {
    text(g, "History builds", x + 10, top + 108, FreeSans9pt7b);
    text(g, "day by day", x + 10, top + 128, FreeSans9pt7b);
    return;
  }
  int xPrev = 0, yPrev = 0;
  for (uint8_t i = 0; i < tile.points; i++) {
    const int px = x + 12 + SPAN * i / (tile.points - 1);
    const int py = top + 90 + HEIGHT - HEIGHT * tile.spark[i] / Markets::SPARK_MAX;
    if (i) {
      g.drawLine(xPrev, yPrev, px, py, 0);
      g.drawLine(xPrev, yPrev + 1, px, py + 1, 0);
    }
    xPrev = px;
    yPrev = py;
  }
  g.fillCircle(xPrev, yPrev, 4, 0);
}

void tile(Adafruit_GFX &g, const Markets::Tile &item, int x) {
  g.drawRect(x, TILE_TOP, TILE_WIDTH, TILE_HEIGHT, 0);
  g.drawRect(x + 1, TILE_TOP + 1, TILE_WIDTH - 2, TILE_HEIGHT - 2, 0);
  if (!item.label[0]) return;
  text(g, item.label, x + 10, TILE_TOP + 22, FreeSansBold9pt7b);
  if (item.ai) {  // Picked by Copilot for this brief.
    g.fillRoundRect(x + TILE_WIDTH - 32, TILE_TOP + 7, 24, 18, 3, 0);
    text(g, "AI", x + TILE_WIDTH - 28, TILE_TOP + 21, FreeSansBold9pt7b, false, 1);
  }
  const GFXfont &valueFont = width(g, item.value, FreeSansBold18pt7b) <= TILE_WIDTH - 18
                                 ? FreeSansBold18pt7b : FreeSansBold12pt7b;
  text(g, item.value, x + 10, TILE_TOP + 56, valueFont);
  ellipsis(g, item.note, x + 10, TILE_TOP + 78, TILE_WIDTH - 18,
           item.old ? FreeSansBold9pt7b : FreeSans9pt7b);
  sparkline(g, item, x, TILE_TOP);
}
}  // namespace

void draw(Adafruit_GFX &g, const Markets::Report &report, Sport::Problem problem,
          int64_t now, int offset) {
  if (!report.available) {
    const char *reason = problem == Sport::Problem::NotFound ? "Markets brief not published yet" :
                         problem == Sport::Problem::BadData ? "Markets brief could not be read" :
                         problem == Sport::Problem::NoNetwork ? "No network: markets not loaded" :
                         problem == Sport::Problem::Unavailable ? "Markets brief unavailable" :
                         "Markets brief not loaded yet";
    text(g, reason, LEFT, 126, FreeSansBold18pt7b);
    text(g, "Fetched with the weather, about once an hour.", LEFT, 165, FreeSans12pt7b);
    return;
  }

  g.drawRect(LEFT, BRIEF_TOP, RIGHT - LEFT, BRIEF_BOTTOM - BRIEF_TOP, 0);
  int x = badge(g, report.ai ? "AI" : "AUTO", LEFT + 12, 68, true) + 10;
  x = text(g, edition(report.edition), x, 86, FreeSansBold12pt7b);
  if (report.when[0]) x = text(g, report.when, x + 10, 86, FreeSans12pt7b);
  if (report.tone[0]) badge(g, report.tone, x + 14, 68, false);
  if (report.next[0]) {
    char next[Markets::WHEN + 16];
    snprintf(next, sizeof(next), "Next brief %s", report.next);
    text(g, next, RIGHT - 12, 86, FreeSans9pt7b, true);
  }
  headline(g, report.head);
  for (size_t i = 0; i < Markets::BULLETS; i++) bullet(g, report.bullets[i], 138 + 46 * i);

  for (size_t i = 0; i < Markets::TILES; i++)
    tile(g, report.tiles[i], LEFT + (TILE_WIDTH + TILE_GAP) * i);

  const bool stale = now > 0 && Sport::stale(now, report.fetchedAt, report.generated,
                                          Schedule::staleAfter(Schedule::Feed::Markets, report.fetchedAt,
                                                               DeviceProfile::ZONE));
  const bool failed = problem != Sport::Problem::None && problem != Sport::Problem::NotTried;
  text(g, stale || failed ? "Showing the last brief received" :
       report.ai ? "Text and AI tiles by Copilot from these numbers; not advice" :
                   "Text from templates; not advice",
       LEFT, 516, FreeSans9pt7b);
  char clock[40], stamp[64];
  Sport::digestClockLabel(report.generated, offset, clock, sizeof(clock));
  snprintf(stamp, sizeof(stamp), "%s %s", stale ? "Stale numbers:" : "Numbers updated", clock);
  text(g, stamp, RIGHT, 516, FreeSansBold9pt7b, true);
}
}  // namespace MarketsView
