// Tech & AI brief: an edition line with the mood heat scale, the lead story across
// the screen, two more stories side by side and a takeaway line with the event
// countdown. Each item has its marks: a watch-list star, NEW or DAY n and the
// newest headline's age. On the review day: the week in review instead.
// Text is 18 pt or larger except the edition line (12 pt), badges and the
// footer (9 pt), and text too long for 18 pt (titles, the takeaway).
#include "tech_view.h"
#include "schedule.h"
#include "device_profile_generated.h"
#include "fonts.h"

#include <stdio.h>
#include <string.h>

namespace TechView {
namespace {
constexpr int LEFT = 20, RIGHT = 772, MID = 396;
// Each item's lens (Dev, Money, World) is a black tab: under the lead's topic
// disc, and on the thick rule above each story.
constexpr int LEAD_X = LEFT + 60, RULE_Y = 296, TAB_W = 50, TAB_H = 24;
constexpr int TAKE_RULE_Y = 456, NO_TAKE_BOTTOM = 498;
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
void ellipsis(Adafruit_GFX &g, const char *s, int x, int y, int room, const GFXfont &font,
              uint16_t color = 0) {
  char line[LINE];
  snprintf(line, sizeof(line), "%s", s);
  size_t n = strlen(line);
  while (n && width(g, line, font) > room) memcpy(line + --n, "...", 4);
  text(g, line, x, y, font, false, color);
}

// Word-wraps `s` over at most `lines` lines; the last one is cut with "...".
// Returns the number of lines used. With `draw` false it only measures, and
// `cut` tells whether the text needed the "...".
int wrap(Adafruit_GFX &g, const char *s, int x, int y, int room, const GFXfont &font,
         int lines, int step, bool draw = true, bool *cut = nullptr) {
  char line[LINE];
  int n = 0;
  if (cut) *cut = false;
  for (; n < lines && *s; n++, y += step) {
    const bool last = n + 1 == lines;
    if (last || width(g, s, font) <= room) {
      if (cut) *cut = width(g, s, font) > room;
      if (draw) ellipsis(g, s, x, y, room, font);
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
      if (cut) *cut = true;
      if (draw) ellipsis(g, s, x, y, room, font);
      return n + 1;
    }
    if (draw) text(g, line, x, y, font);
    s += at + 1;
  }
  return n;
}

// Bold 24 pt when the whole text fits in `lines` lines, else bold 18 pt in
// `small` lines. Returns the baseline below the last line drawn.
int headline(Adafruit_GFX &g, const char *s, int x, int y, int room, int lines, int small) {
  bool cut;
  wrap(g, s, x, y, room, FreeSansBold24pt7b, lines, 42, false, &cut);
  if (!cut) return y + 42 * wrap(g, s, x, y, room, FreeSansBold24pt7b, lines, 42);
  return y + 34 * wrap(g, s, x, y - 4, room, FreeSansBold18pt7b, small, 34) - 4;
}

// The bold title, or a smaller bold font when it doesn't fit.
void title(Adafruit_GFX &g, const char *s, int x, int y, int room, const GFXfont &large,
           const GFXfont &small, uint16_t color = 0) {
  if (width(g, s, large) <= room) text(g, s, x, y, large, false, color);
  else ellipsis(g, s, x, y, room, small, color);
}

// A black pill with white bold 9 pt text, right-aligned at `right`.
void pill(Adafruit_GFX &g, const char *label, int right, int cy) {
  const int w = width(g, label, FreeSansBold9pt7b) + 14;
  g.fillRoundRect(right - w, cy - 11, w, 23, 5, 0);
  text(g, label, right - w + 7, cy + 6, FreeSansBold9pt7b, false, 1);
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
    case Tech::Icon::World:
      for (int d = 0; d < 2; d++) {
        g.drawCircle(cx, cy, s(9) - d, 1);
        g.drawFastHLine(cx - s(9), cy - 1 + d, 2 * s(9) + 1, 1);
        g.drawFastVLine(cx - 1 + d, cy - s(9), 2 * s(9) + 1, 1);
      }
      g.drawLine(cx - s(4), cy - s(8), cx - s(4), cy + s(8), 1);
      g.drawLine(cx + s(4), cy - s(8), cx + s(4), cy + s(8), 1);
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

// One heat-scale segment for mood `level` (1 COLD blank .. 5 HOT black).
void heat(Adafruit_GFX &g, int level, int left, int top, int w, int h) {
  g.drawRect(left, top, w, h, 0);
  for (int py = top + 1; py < top + h - 1; py++)
    for (int px = left + 1; px < left + w - 1; px++) {
      const bool ink = level == 2   ? px % 3 == 0 && py % 3 == 0
                       : level == 3 ? (px + py) % 2 == 0
                       : level == 4 ? px % 2 == 0
                                    : level == 5;
      if (ink) g.drawPixel(px, py, 0);
    }
}

// The mood on a COLD..HOT heat scale (blank, dots, checks, stripes, black):
// a black pointer above the current level, a hollow pointer at the previous
// brief's level, a line under the scale spanning the moods of the history
// (up to seven briefs) and, after the label, the direction of the change.
void mood(Adafruit_GFX &g, const Tech::Report &report, int x) {
  static const char *const labels[] = {"", "COLD", "COOL", "MIXED", "WARM", "HOT"};
  constexpr int STEP = 34, W = 31, TOP = 71, H = 11;
  for (int level = 0; level < Tech::MOOD_MAX; level++) heat(g, level + 1, x + level * STEP, TOP, W, H);
  const auto centre = [&](int level) { return x + (level - 1) * STEP + W / 2; };
  const size_t history = strlen(report.moods);
  const int previous = history >= 2 ? report.moods[history - 2] - '0' : 0;
  if (previous && previous != report.mood) {
    const int cx = centre(previous);
    g.drawTriangle(cx, TOP - 2, cx - 6, TOP - 9, cx + 6, TOP - 9, 0);
  }
  int low = report.mood, high = report.mood;
  for (size_t i = 0; i < history; i++) {
    const int level = report.moods[i] - '0';
    if (level < low) low = level;
    if (level > high) high = level;
  }
  if (low < high) {
    const int y = TOP + H + 4, from = centre(low), to = centre(high);
    g.fillRect(from, y, to - from + 1, 2, 0);
    g.fillRect(from - 1, y - 3, 2, 8, 0);
    g.fillRect(to, y - 3, 2, 8, 0);
  }
  const int cx = centre(report.mood);
  g.fillTriangle(cx, TOP - 1, cx - 7, TOP - 9, cx + 7, TOP - 9, 0);
  x = text(g, labels[report.mood], x + Tech::MOOD_MAX * STEP + 6, 86, FreeSansBold12pt7b);
  if (previous && previous != report.mood) {
    const int ax = x + 12, ay = 78;
    if (report.mood > previous) g.fillTriangle(ax, ay - 6, ax - 6, ay + 3, ax + 6, ay + 3, 0);
    else g.fillTriangle(ax, ay + 6, ax - 6, ay - 3, ax + 6, ay - 3, 0);
  }
}

// The lead's coverage under its tabs: the number in bold 12 pt, the rest of
// the label below it in 9 pt ("6 reports" -> "6" / "reports").
void leadCover(Adafruit_GFX &g, const char *cover, int cx, int top) {
  if (!cover[0]) return;
  char number[Tech::COVER];
  snprintf(number, sizeof(number), "%s", cover);
  char *space = strchr(number, ' ');
  if (space) *space = '\0';
  centered(g, number, cx, top + 18, FreeSansBold12pt7b, 0);
  if (space) centered(g, cover + (space - number) + 1, cx, top + 34, FreeSans9pt7b, 0);
}

// The lens as a white symbol on a black tab centred on (cx, cy): </> for Dev,
// a rising chart for Money, a globe for World. None draws nothing.
void lensTab(Adafruit_GFX &g, Tech::Lens lens, int cx, int cy) {
  if (lens == Tech::Lens::None) return;
  g.fillRoundRect(cx - TAB_W / 2, cy - TAB_H / 2, TAB_W, TAB_H, 5, 0);
  for (int d = 0; d < 2; d++) {
    if (lens == Tech::Lens::Dev) {
      g.drawLine(cx - 8 + d, cy - 6, cx - 14 + d, cy, 1);
      g.drawLine(cx - 14 + d, cy, cx - 8 + d, cy + 6, 1);
      g.drawLine(cx + 8 + d, cy - 6, cx + 14 + d, cy, 1);
      g.drawLine(cx + 14 + d, cy, cx + 8 + d, cy + 6, 1);
      g.drawLine(cx + 2 + d, cy - 7, cx - 2 + d, cy + 7, 1);
    } else if (lens == Tech::Lens::Money) {
      g.drawLine(cx - 15, cy + 6 - d, cx - 6, cy - 1 - d, 1);
      g.drawLine(cx - 6, cy - 1 - d, cx, cy + 3 - d, 1);
      g.drawLine(cx, cy + 3 - d, cx + 11, cy - 6 - d, 1);
    } else {
      g.drawCircle(cx, cy, 9 - d, 1);
      g.drawFastHLine(cx - 9, cy - 1 + d, 19, 1);
      g.drawFastVLine(cx - 1 + d, cy - 9, 19, 1);
    }
  }
  if (lens == Tech::Lens::Money) g.fillTriangle(cx + 15, cy - 9, cx + 6, cy - 8, cx + 13, cy - 1, 1);
  if (lens == Tech::Lens::World) {
    g.drawLine(cx - 4, cy - 8, cx - 4, cy + 8, 1);
    g.drawLine(cx + 4, cy - 8, cx + 4, cy + 8, 1);
  }
}

// A filled five-point star of outer radius r.
void star(Adafruit_GFX &g, int cx, int cy, int r, uint16_t color) {
  static const int8_t P[10][2] = {{0, -100}, {22, -31}, {95, -31}, {36, 12}, {59, 81},
                                  {0, 38},   {-59, 81}, {-36, 12}, {-95, -31}, {-22, -31}};
  for (int i = 0; i < 10; i++) {
    const int j = (i + 1) % 10;
    g.fillTriangle(cx, cy, cx + P[i][0] * r / 100, cy + P[i][1] * r / 100,
                   cx + P[j][0] * r / 100, cy + P[j][1] * r / 100, color);
  }
}

// "NEW", "DAY 2" (empty for none) and the age of the newest headline, "3h" or
// "2d" (empty when the clock or the time is unknown, or when it is over 30 days:
// the clock must be wrong).
void runText(uint8_t run, char *out, size_t size) {
  if (run == 1) snprintf(out, size, "NEW");
  else if (run >= 2) snprintf(out, size, "DAY %u", static_cast<unsigned>(run - 1));
  else out[0] = '\0';
}

void ageText(uint32_t published, int64_t now, char *out, size_t size) {
  out[0] = '\0';
  if (!now || !published || now < published) return;
  const int64_t hours = (now - published) / 3600;
  if (hours > 30 * 24) return;
  if (hours < 48) snprintf(out, size, "%dh", static_cast<int>(hours < 1 ? 1 : hours));
  else snprintf(out, size, "%dd", static_cast<int>(hours / 24));
}

// The item's marks in an outlined white box centred on cy from x: a star for a
// watch-list match, then the run and (when `age` is not null) its age.
// Returns the box's right edge, or x when there is nothing to show.
int marks(Adafruit_GFX &g, uint8_t run, uint8_t watch, const char *age, int x, int cy) {
  char label[24], runLabel[8];
  runText(run, runLabel, sizeof(runLabel));
  snprintf(label, sizeof(label), "%s%s%s", runLabel, runLabel[0] && age && age[0] ? "  " : "",
           age ? age : "");
  if (!label[0] && !watch) return x;
  const int starW = watch ? 18 : 0, textW = label[0] ? width(g, label, FreeSansBold9pt7b) : -4;
  const int w = 12 + starW + textW;
  g.fillRoundRect(x, cy - 11, w, 23, 5, 1);
  g.drawRoundRect(x, cy - 11, w, 23, 5, 0);
  g.drawRoundRect(x + 1, cy - 10, w - 2, 21, 4, 0);
  if (watch) star(g, x + 6 + 8, cy, 8, 0);
  if (label[0]) text(g, label, x + 6 + starW, cy + 6, FreeSansBold9pt7b);
  return x + w;
}

// The countdown to the nearest event: a calendar, then "CES 6d" or "CES now",
// right-aligned at `right` on `baseline`. Returns its left edge (right if none).
int countdown(Adafruit_GFX &g, const Tech::Report &report, int right, int baseline) {
  if (!report.event[0]) return right;
  char label[Tech::EVENT + 8];
  if (report.eventDays) snprintf(label, sizeof(label), "%s %ud", report.event, report.eventDays);
  else snprintf(label, sizeof(label), "%s now", report.event);
  const int x = right - width(g, label, FreeSansBold12pt7b);
  text(g, label, x, baseline, FreeSansBold12pt7b);
  const int cx = x - 26, top = baseline - 16;
  g.drawRect(cx, top, 20, 18, 0);
  g.drawRect(cx + 1, top + 1, 18, 16, 0);
  g.fillRect(cx, top, 20, 6, 0);
  g.fillRect(cx + 4, top - 3, 3, 5, 0);
  g.fillRect(cx + 13, top - 3, 3, 5, 0);
  for (int i = 0; i < 3; i++) g.fillRect(cx + 4 + i * 5, top + 10, 3, 3, 0);
  return cx;
}

// The topic disc with the lens tab under it, then the headline in bold 24 pt
// (bold 18 pt when long) and up to three lines of 18 pt text on why it
// matters, down to the stories' rule.
void lead(Adafruit_GFX &g, const Tech::Report &report, int64_t now) {
  const int room = RIGHT - LEAD_X, cx = LEFT + TAB_W / 2;
  const int top = report.leadTitle[0] ? 122 : 140;
  icon(g, report.leadIcon, cx, top, 20);
  if (report.leadWatch) {  // Watch-list star on the disc's upper right.
    g.fillCircle(cx + 18, top - 17, 11, 1);
    star(g, cx + 18, top - 17, 10, 0);
  }
  const int tab = top + (report.leadIcon == Tech::Icon::None ? 0 : 38);
  lensTab(g, report.leadLens, cx, tab);
  const int coverTop = tab + (report.leadLens == Tech::Lens::None ? 0 : 20);
  leadCover(g, report.leadCover, cx, coverTop);
  // The lead's run in a box under its coverage, the age below.
  int y = report.leadCover[0] ? coverTop + 50 : coverTop + 16;
  char box[8], age[8];
  runText(report.leadRun, box, sizeof(box));
  ageText(report.leadPublished, now, age, sizeof(age));
  if (box[0]) {
    marks(g, report.leadRun, 0, nullptr, cx - (width(g, box, FreeSansBold9pt7b) + 12) / 2, y);
    y += 30;
  } else {
    y += 8;
  }
  if (age[0]) centered(g, age, cx, y, FreeSansBold12pt7b, 0);
  if (report.leadTitle[0]) {
    const int y = headline(g, report.leadTitle, LEAD_X, 136, room, 2, 2) - 4;
    const int lines = (RULE_Y - 10 - y) / 32 + 1;
    wrap(g, report.lead, LEAD_X, y, room, FreeSans18pt7b, lines < 3 ? lines : 3, 32);
  } else {  // AUTO: the top headline as published.
    headline(g, report.lead, LEAD_X, 136, room, 3, 5);
  }
}

// A thick rule with the lens tab and the coverage pill, then the icon, mark and
// bold 18 pt title on the first line and 18 pt text across the column down to
// `bottom`. A story that needs attention now gets a black title band with the
// "!" at its end. An AUTO headline wraps beside the icon.
void story(Adafruit_GFX &g, const Tech::Story &item, int x0, int x1, int bottom, int64_t now) {
  g.fillRect(x0, RULE_Y, x1 - x0, 3, 0);
  lensTab(g, item.lens, x0 + TAB_W / 2, RULE_Y + 1);
  char age[8];
  ageText(item.published, now, age, sizeof(age));
  marks(g, item.run, item.watch, age, x0 + (item.lens == Tech::Lens::None ? 0 : TAB_W + 6),
        RULE_Y + 1);
  if (item.cover[0]) pill(g, item.cover, x1, RULE_Y + 1);
  if (!item.text[0]) return;
  constexpr int TITLE_Y = RULE_Y + 50, STEP = 32;
  const bool band = item.title[0] && item.signal == Tech::Signal::Alert;
  if (band) {
    g.fillRect(x0, TITLE_Y - 32, x1 - x0, 40, 0);
    g.fillCircle(x0 + 20, TITLE_Y - 12, 19, 1);
    icon(g, item.icon, x0 + 20, TITLE_Y - 12, 17);
    g.drawCircle(x1 - 16, TITLE_Y - 12, 11, 1);
    g.drawCircle(x1 - 16, TITLE_Y - 12, 10, 1);
    centered(g, "!", x1 - 16, TITLE_Y - 5, FreeSansBold12pt7b, 1);
    title(g, item.title, x0 + 48, TITLE_Y, x1 - 36 - x0 - 48, FreeSansBold18pt7b,
          FreeSansBold12pt7b, 1);
  } else {
    icon(g, item.icon, x0 + 18, TITLE_Y - 12, 17);
    signal(g, item.signal, x0 + 50, TITLE_Y - 12);
  }
  const int x = x0 + (item.signal == Tech::Signal::None ? 44 : 68);
  if (item.title[0]) {
    if (!band) title(g, item.title, x, TITLE_Y, x1 - 4 - x, FreeSansBold18pt7b, FreeSansBold12pt7b);
    const int y = TITLE_Y + 34;
    wrap(g, item.text, x0 + 2, y, x1 - 6 - x0, FreeSans18pt7b, (bottom - 10 - y) / STEP + 1, STEP);
  } else {
    wrap(g, item.text, x, TITLE_Y, x1 - 4 - x, FreeSans18pt7b,
         (bottom - 10 - TITLE_Y) / STEP + 1, STEP);
  }
}
// The lead, the two stories and the takeaway.
void body(Adafruit_GFX &g, const Tech::Report &report, int64_t now) {
  lead(g, report, now);
  // Without a takeaway (AUTO) the stories use the room down to the footer.
  const int bottom = report.take[0] ? TAKE_RULE_Y : NO_TAKE_BOTTOM;
  g.fillRect(MID - 1, RULE_Y, 2, bottom - RULE_Y - 6, 0);
  story(g, report.story[0], LEFT, MID - 6, bottom, now);
  story(g, report.story[1], MID + 8, RIGHT, bottom, now);
  if (!report.take[0]) return;
  g.fillRect(LEFT, TAKE_RULE_Y, RIGHT - LEFT, 2, 0);
  const int x = badge(g, "TAKEAWAY", LEFT, 468, true) + 10;
  const int room = RIGHT - x;
  if (width(g, report.take, FreeSans18pt7b) <= room) text(g, report.take, x, 491, FreeSans18pt7b);
  else ellipsis(g, report.take, x, 489, room, FreeSans12pt7b);
}

// The week in review: up to five rows, each the brief's day and its mood as a
// heat segment on the left and the lead story in bold 18 pt over two lines.
void week(Adafruit_GFX &g, const Tech::Report &report) {
  constexpr int TOP = 100, ROW = 80, TEXT_X = 132;
  int y = TOP;
  for (const Tech::WeekRow &row : report.week) {
    if (!row.title[0]) break;
    if (y > TOP) g.drawFastHLine(LEFT, y - 6, RIGHT - LEFT, 0);
    text(g, row.day, LEFT, y + 26, FreeSansBold12pt7b);
    if (row.mood) heat(g, row.mood, LEFT, y + 38, 62, 14);
    wrap(g, row.title, TEXT_X, y + 28, RIGHT - TEXT_X, FreeSansBold18pt7b, 2, 32);
    y += ROW;
  }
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

  const bool weekly = report.weekly && report.week[0].title[0];
  int x = badge(g, weekly ? "WEEK" : report.ai ? "AI" : "AUTO", LEFT, 68, true) + 10;
  char heading[Tech::WHEN + 8];
  if (weekly) snprintf(heading, sizeof(heading), "In review");
  else snprintf(heading, sizeof(heading), "%s%s", report.edition[0] ? report.edition : "Tech",
                report.edition[0] ? " brief" : "");
  x = text(g, heading, x, 86, FreeSansBold12pt7b);
  if (report.when[0] && !weekly) text(g, report.when, x + 10, 86, FreeSans12pt7b);
  if (report.mood && !weekly) mood(g, report, 360);
  int nextLeft = RIGHT;
  if (report.next[0]) {
    char next[Tech::WHEN + 12];
    snprintf(next, sizeof(next), "Next %s", report.next);
    text(g, next, RIGHT, 86, FreeSans9pt7b, true);
    nextLeft = RIGHT - width(g, next, FreeSans9pt7b);
  }
  // The countdown: here when the line has room (no mood scale), else in the footer.
  const bool countdownHere = !report.mood || weekly;
  if (countdownHere) countdown(g, report, nextLeft - 16, 86);
  if (weekly) week(g, report);
  else body(g, report, now);

  const bool stale = now > 0 && Sport::stale(now, report.fetchedAt, report.generated,
                                          Schedule::staleAfter(Schedule::Feed::Tech, report.fetchedAt,
                                                               DeviceProfile::ZONE));
  const bool failed = problem != Sport::Problem::None && problem != Sport::Problem::NotTried;
  text(g, stale || failed ? "Showing the last brief received" :
       weekly    ? "The week's most reported lead stories; briefs resume Sunday" :
       report.ai ? "Written by Copilot from news headlines; not advice" :
                   "Techmeme, Hacker News, GitHub Changelog, The Verge",
       LEFT, 516, FreeSans9pt7b);
  char clock[40], stamp[64];
  Sport::digestClockLabel(report.generated, offset, clock, sizeof(clock));
  snprintf(stamp, sizeof(stamp), "%s %s", stale ? "Stale:" : "Updated", clock);
  text(g, stamp, RIGHT, 516, FreeSansBold9pt7b, true);
  if (!countdownHere) countdown(g, report, RIGHT - width(g, stamp, FreeSansBold9pt7b) - 18, 518);
}
}  // namespace TechView
