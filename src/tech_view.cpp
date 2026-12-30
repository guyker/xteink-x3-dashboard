// Tech & AI brief: an edition line with the mood gauge, the lead story across
// the screen, Dev and Investor radars side by side and a takeaway line. Text
// is 12 pt or larger; 9 pt only for badges and the footer.
#include "tech_view.h"
#include "fonts.h"

#include <stdio.h>
#include <string.h>

namespace TechView {
namespace {
constexpr int LEFT = 20, RIGHT = 772, MID = 396;
// Each radar opens with a thick rule and a black tab: </> for Dev, a rising
// chart for Investor (no text labels, so the stories get the room).
constexpr int LEAD_X = LEFT + 52, RULE_Y = 236, TAB_W = 50, TAB_H = 24, STORY_TOP = 254;
constexpr int TAKE_RULE_Y = 462, NO_TAKE_BOTTOM = 498;
constexpr size_t LINE = Tech::LEAD_TEXT + 4;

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

void centered(Adafruit_GFX &g, const char *s, int cx, int baseline, const GFXfont &font,
              uint16_t color) {
  text(g, s, cx - width(g, s, font) / 2, baseline, font, false, color);
}

// Cut to `room` pixels with "..." if needed.
void ellipsis(Adafruit_GFX &g, const char *s, int x, int y, int room, const GFXfont &font) {
  char line[LINE];
  snprintf(line, sizeof(line), "%s", s);
  size_t n = strlen(line);
  while (n && width(g, line, font) > room) memcpy(line + --n, "...", 4);
  text(g, line, x, y, font);
}

// Word-wraps `s` over at most `lines` lines; the last one is cut with "...".
// Returns the number of lines drawn.
int wrap(Adafruit_GFX &g, const char *s, int x, int y, int room, const GFXfont &font,
         int lines, int step) {
  char line[LINE];
  int n = 0;
  for (; n < lines && *s; n++, y += step) {
    if (n + 1 == lines || width(g, s, font) <= room) {
      ellipsis(g, s, x, y, room, font);
      return n + 1;
    }
    snprintf(line, sizeof(line), "%s", s);
    size_t at = strlen(line);
    while (at) {
      while (at && line[at] != ' ') --at;
      if (!at) break;
      line[at] = '\0';
      if (width(g, line, font) <= room) break;
    }
    if (!at) {  // One long word: cut it.
      ellipsis(g, s, x, y, room, font);
      return n + 1;
    }
    text(g, line, x, y, font);
    s += at + 1;
  }
  return n;
}

// The bold title, or a smaller bold font when it doesn't fit.
void title(Adafruit_GFX &g, const char *s, int x, int y, int room, const GFXfont &large,
           const GFXfont &small) {
  if (width(g, s, large) <= room) text(g, s, x, y, large);
  else ellipsis(g, s, x, y, room, small);
}

int badge(Adafruit_GFX &g, const char *label, int x, int y, bool filled) {
  const int w = width(g, label, FreeSansBold9pt7b) + 14;
  if (filled) g.fillRoundRect(x, y, w, 24, 4, 0);
  else g.drawRoundRect(x, y, w, 24, 4, 0);
  text(g, label, x + 7, y + 17, FreeSansBold9pt7b, false, filled ? 1 : 0);
  return x + w;
}

// A white symbol on a black disc of radius r (drawn at r = 13, scaled).
void icon(Adafruit_GFX &g, Tech::Icon kind, int cx, int cy, int r) {
  if (kind == Tech::Icon::None) return;
  g.fillCircle(cx, cy, r, 0);
  auto s = [r](int v) { return v * r / 13; };
  switch (kind) {
    case Tech::Icon::Ai:
      centered(g, "AI", cx, cy + 6, r > 16 ? FreeSansBold12pt7b : FreeSansBold9pt7b, 1);
      break;
    case Tech::Icon::Chip:
      g.drawRect(cx - s(6), cy - s(6), s(12) + 1, s(12) + 1, 1);
      g.drawRect(cx - s(5), cy - s(5), s(10) + 1, s(10) + 1, 1);
      for (int o : {-3, 0, 3}) {
        g.drawFastVLine(cx + s(o), cy - s(9), s(3), 1);
        g.drawFastVLine(cx + s(o), cy + s(7), s(3), 1);
        g.drawFastHLine(cx - s(9), cy + s(o), s(3), 1);
        g.drawFastHLine(cx + s(7), cy + s(o), s(3), 1);
      }
      break;
    case Tech::Icon::Cloud:
      g.fillCircle(cx - s(4), cy + s(1), s(4), 1);
      g.fillCircle(cx + s(1), cy - s(2), s(5), 1);
      g.fillCircle(cx + s(5), cy + s(2), s(3), 1);
      g.fillRect(cx - s(4), cy + s(1), s(9), s(4) + 1, 1);
      break;
    case Tech::Icon::Code:
      for (int d = 0; d < 2; d++) {
        g.drawLine(cx - s(3) + d, cy - s(6), cx - s(8) + d, cy, 1);
        g.drawLine(cx - s(8) + d, cy, cx - s(3) + d, cy + s(6), 1);
        g.drawLine(cx + s(3) + d, cy - s(6), cx + s(8) + d, cy, 1);
        g.drawLine(cx + s(8) + d, cy, cx + s(3) + d, cy + s(6), 1);
        g.drawLine(cx + s(1) + d, cy - s(7), cx - s(1) + d, cy + s(7), 1);
      }
      break;
    case Tech::Icon::Deal:
      centered(g, "$", cx, cy + s(8), r > 16 ? FreeSansBold18pt7b : FreeSansBold12pt7b, 1);
      break;
    case Tech::Icon::Security:
      g.fillRect(cx - s(7), cy - s(8), s(14) + 1, s(7), 1);
      g.fillTriangle(cx - s(7), cy - s(2), cx + s(7), cy - s(2), cx, cy + s(9), 1);
      break;
    case Tech::Icon::Power:
      g.fillTriangle(cx + s(3), cy - s(10), cx - s(6), cy + s(2), cx + s(1), cy + s(1), 1);
      g.fillTriangle(cx - s(3), cy + s(10), cx + s(6), cy - s(2), cx - s(1), cy - s(1), 1);
      break;
    case Tech::Icon::Policy:
      g.fillRect(cx - s(8), cy - s(6), s(16) + 1, 2, 1);
      g.fillRect(cx - 1, cy - s(9), 3, s(16), 1);
      g.fillRect(cx - s(5), cy + s(6), s(10) + 1, 2, 1);
      g.fillTriangle(cx - s(8), cy - s(4), cx - s(11), cy + s(2), cx - s(5), cy + s(2), 1);
      g.fillTriangle(cx + s(8), cy - s(4), cx + s(5), cy + s(2), cx + s(11), cy + s(2), 1);
      break;
    case Tech::Icon::Israel:
      for (int d = 0; d < 2; d++) {
        g.drawTriangle(cx, cy - s(9) + d, cx + s(8) - d, cy + s(5), cx - s(8) + d, cy + s(5), 1);
        g.drawTriangle(cx, cy + s(9) - d, cx + s(8) - d, cy - s(5), cx - s(8) + d, cy - s(5), 1);
      }
      break;
    default:
      break;
  }
}

void signal(Adafruit_GFX &g, Tech::Signal kind, int cx, int cy) {
  switch (kind) {
    case Tech::Signal::Up:
      g.fillTriangle(cx, cy - 7, cx + 7, cy + 6, cx - 7, cy + 6, 0);
      break;
    case Tech::Signal::Down:
      g.fillTriangle(cx, cy + 7, cx + 7, cy - 6, cx - 7, cy - 6, 0);
      break;
    case Tech::Signal::Flat:
      g.fillCircle(cx, cy, 5, 0);
      break;
    case Tech::Signal::Alert:
      g.drawCircle(cx, cy, 9, 0);
      g.drawCircle(cx, cy, 8, 0);
      centered(g, "!", cx, cy + 6, FreeSansBold9pt7b, 0);
      break;
    default:
      break;
  }
}

void mood(Adafruit_GFX &g, uint8_t level, int x) {
  static const char *const labels[] = {"", "COLD", "COOL", "MIXED", "WARM", "HOT"};
  x = text(g, "Mood", x, 86, FreeSans12pt7b) + 10;
  for (uint8_t i = 0; i < Tech::MOOD_MAX; i++, x += 19) {
    if (i < level) g.fillRect(x, 70, 16, 16, 0);
    else {
      g.drawRect(x, 70, 16, 16, 0);
      g.drawRect(x + 1, 71, 14, 14, 0);
    }
  }
  text(g, labels[level], x + 6, 86, FreeSansBold12pt7b);
}

// The headline takes up to two bold 18 pt lines; the text fills the rest of
// the lead area (three lines under a one-line headline, else two).
void lead(Adafruit_GFX &g, const Tech::Report &report) {
  const int room = RIGHT - LEAD_X;
  if (report.leadTitle[0]) {
    icon(g, report.leadIcon, LEFT + 20, 124, 20);
    const int lines = wrap(g, report.leadTitle, LEAD_X, 130, room, FreeSansBold18pt7b, 2, 34);
    wrap(g, report.lead, LEAD_X, 130 + 34 * lines - 4, room, FreeSans12pt7b, lines == 1 ? 3 : 2,
         26);
  } else {  // AUTO: the top headline as published.
    icon(g, report.leadIcon, LEFT + 20, 150, 20);
    wrap(g, report.lead, LEAD_X, 130, room, FreeSansBold18pt7b, 3, 34);
  }
}

// Icon, mark and bold 18 pt title on the first line, then up to two lines of
// 12 pt text (four for an AUTO headline).
void story(Adafruit_GFX &g, const Tech::Story &item, int x0, int x1, int top) {
  if (!item.text[0]) return;
  icon(g, item.icon, x0 + 17, top + 17, 15);
  signal(g, item.signal, x0 + 45, top + 17);
  const int x = x0 + 60, room = x1 - 8 - x;
  if (item.title[0]) {
    title(g, item.title, x, top + 28, room, FreeSansBold18pt7b, FreeSansBold12pt7b);
    wrap(g, item.text, x, top + 58, room, FreeSans12pt7b, 2, 26);
  } else {
    wrap(g, item.text, x, top + 22, room, FreeSans12pt7b, 4, 25);
  }
}

enum class Radar { Dev, Investor };

void radar(Adafruit_GFX &g, Radar kind, const Tech::Story (&items)[Tech::STORIES], int x0,
           int x1, int height) {
  g.fillRect(x0, RULE_Y, x1 - x0, 3, 0);
  const int cx = x0 + TAB_W / 2, cy = RULE_Y + 1;
  g.fillRoundRect(x0, cy - TAB_H / 2, TAB_W, TAB_H, 5, 0);
  if (kind == Radar::Dev) {
    for (int d = 0; d < 2; d++) {
      g.drawLine(cx - 8 + d, cy - 6, cx - 14 + d, cy, 1);
      g.drawLine(cx - 14 + d, cy, cx - 8 + d, cy + 6, 1);
      g.drawLine(cx + 8 + d, cy - 6, cx + 14 + d, cy, 1);
      g.drawLine(cx + 14 + d, cy, cx + 8 + d, cy + 6, 1);
      g.drawLine(cx + 2 + d, cy - 7, cx - 2 + d, cy + 7, 1);
    }
  } else {
    for (int d = 0; d < 2; d++) {
      g.drawLine(cx - 15, cy + 6 - d, cx - 6, cy - 1 - d, 1);
      g.drawLine(cx - 6, cy - 1 - d, cx, cy + 3 - d, 1);
      g.drawLine(cx, cy + 3 - d, cx + 11, cy - 6 - d, 1);
    }
    g.fillTriangle(cx + 15, cy - 9, cx + 6, cy - 8, cx + 13, cy - 1, 1);
  }
  for (size_t i = 0; i < Tech::STORIES; i++)
    story(g, items[i], x0, x1, STORY_TOP + height * static_cast<int>(i));
}
}  // namespace

void draw(Adafruit_GFX &g, const Tech::Report &report, Sport::Problem problem, int64_t now,
          int offset) {
  if (!report.available) {
    const char *reason = problem == Sport::Problem::NotFound ? "Tech brief not published yet" :
                         problem == Sport::Problem::BadData ? "Tech brief could not be read" :
                         problem == Sport::Problem::NoNetwork ? "No network: tech not loaded" :
                         problem == Sport::Problem::Unavailable ? "Tech brief unavailable" :
                         "Tech brief not loaded yet";
    text(g, reason, LEFT, 126, FreeSansBold18pt7b);
    text(g, "Fetched with the weather, about once an hour.", LEFT, 165, FreeSans12pt7b);
    return;
  }

  int x = badge(g, report.ai ? "AI" : "AUTO", LEFT, 68, true) + 10;
  char heading[Tech::WHEN + 8];
  snprintf(heading, sizeof(heading), "%s%s", report.edition[0] ? report.edition : "Tech",
           report.edition[0] ? " brief" : "");
  x = text(g, heading, x, 86, FreeSansBold12pt7b);
  if (report.when[0]) text(g, report.when, x + 10, 86, FreeSans12pt7b);
  if (report.mood) mood(g, report.mood, 360);
  if (report.next[0]) {
    char next[Tech::WHEN + 12];
    snprintf(next, sizeof(next), "Next %s", report.next);
    text(g, next, RIGHT, 86, FreeSans9pt7b, true);
  }
  lead(g, report);

  // Without a takeaway (AUTO) the stories use the room down to the footer.
  const int bottom = report.take[0] ? TAKE_RULE_Y : NO_TAKE_BOTTOM;
  const int height = (bottom - STORY_TOP) / static_cast<int>(Tech::STORIES);
  g.fillRect(MID - 1, RULE_Y, 2, bottom - RULE_Y - 6, 0);
  radar(g, Radar::Dev, report.dev, LEFT, MID - 6, height);
  radar(g, Radar::Investor, report.inv, MID + 8, RIGHT, height);

  if (report.take[0]) {
    g.fillRect(LEFT, TAKE_RULE_Y, RIGHT - LEFT, 2, 0);
    x = badge(g, "TAKEAWAY", LEFT, 471, true) + 10;
    const int room = RIGHT - x;
    if (width(g, report.take, FreeSans12pt7b) <= room) text(g, report.take, x, 490, FreeSans12pt7b);
    else ellipsis(g, report.take, x, 489, room, FreeSans9pt7b);
  }

  const bool stale = now > 0 && Sport::stale(now, report.fetchedAt, report.generated);
  const bool failed = problem != Sport::Problem::None && problem != Sport::Problem::NotTried;
  text(g, stale || failed ? "Showing the last brief received" :
       report.ai ? "Picked and written by Copilot from news headlines; not advice" :
                   "Techmeme, Hacker News, GitHub Changelog, The Verge",
       LEFT, 516, FreeSans9pt7b);
  char clock[40], stamp[64];
  Sport::digestClockLabel(report.generated, offset, clock, sizeof(clock));
  snprintf(stamp, sizeof(stamp), "%s %s", stale ? "Stale:" : "Updated", clock);
  text(g, stamp, RIGHT, 516, FreeSansBold9pt7b, true);
}
}  // namespace TechView
