// Tech & AI brief: an edition line with the mood heat scale, the lead story across
// the screen, two more stories side by side and a takeaway line.
// Text is 18 pt or larger except the edition line (12 pt), badges and the
// footer (9 pt), and text too long for 18 pt (titles, the takeaway).
#include "tech_view.h"
#include "fonts.h"

#include <qrcode.h>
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
// The QR code's bottom: a white margin of at least two modules above the
// right story's coverage pill, which rises above the rule.
constexpr int QR_BOTTOM = RULE_Y - 18;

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

// The mood on a COLD..HOT heat scale (blank, dots, checks, stripes, black):
// a black pointer above the current level, a hollow pointer at the previous
// brief's level, a line under the scale spanning the moods of the history
// (up to seven briefs) and, after the label, the direction of the change.
void mood(Adafruit_GFX &g, const Tech::Report &report, int x) {
  static const char *const labels[] = {"", "COLD", "COOL", "MIXED", "WARM", "HOT"};
  constexpr int STEP = 34, W = 31, TOP = 71, H = 11;
  for (int level = 0; level < Tech::MOOD_MAX; level++) {
    const int left = x + level * STEP;
    g.drawRect(left, TOP, W, H, 0);
    for (int py = TOP + 1; py < TOP + H - 1; py++)
      for (int px = left + 1; px < left + W - 1; px++) {
        const bool ink = level == 1   ? px % 3 == 0 && py % 3 == 0
                         : level == 2 ? (px + py) % 2 == 0
                         : level == 3 ? px % 2 == 0
                                      : level == 4;
        if (ink) g.drawPixel(px, py, 0);
      }
  }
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

// esp_qrcode_generate() calls back without a context, so the target is here.
// With no canvas it only measures.
struct QrTarget {
  Adafruit_GFX *g;
  int right, bottom, scale, size;
};
QrTarget qrTarget;

void drawQr(esp_qrcode_handle_t qr) {
  const int modules = esp_qrcode_get_size(qr), s = qrTarget.scale;
  qrTarget.size = modules * s;
  if (!qrTarget.g) return;
  const int x0 = qrTarget.right - qrTarget.size, y0 = qrTarget.bottom - qrTarget.size;
  for (int y = 0; y < modules; y++)
    for (int x = 0; x < modules; x++)
      if (esp_qrcode_get_module(qr, x, y)) qrTarget.g->fillRect(x0 + x * s, y0 + y * s, s, s, 0);
}

// The QR code's width in pixels with its bottom-right corner at (right, bottom),
// or 0 when it can't be encoded. Low error correction keeps the modules large;
// the encoder raises it when the version has room.
int qr(Adafruit_GFX *g, const char *text, int right, int bottom, int scale) {
  qrTarget = {g, right, bottom, scale, 0};
  esp_qrcode_config_t config = {drawQr, 4, ESP_QRCODE_ECC_LOW};
  return text && text[0] && scale > 0 && esp_qrcode_generate(&config, text) == ESP_OK
             ? qrTarget.size : 0;
}

// The topic disc with the lens tab under it, then the headline in bold 24 pt
// (bold 18 pt when long) and up to three lines of 18 pt text on why it
// matters, down to the stories' rule. A QR code `code` pixels wide sits at the
// right above the rule; the headline narrows too when the code reaches it.
void lead(Adafruit_GFX &g, const Tech::Report &report, int code) {
  constexpr int GAP = 14, HEADLINE_BOTTOM = 188;
  const int full = RIGHT - LEAD_X, cx = LEFT + TAB_W / 2;
  const int room = code ? full - code - GAP : full;
  const int headRoom = code > QR_BOTTOM - HEADLINE_BOTTOM ? room : full;
  const int top = report.leadTitle[0] ? 122 : 140;
  icon(g, report.leadIcon, cx, top, 20);
  const int tab = top + (report.leadIcon == Tech::Icon::None ? 0 : 38);
  lensTab(g, report.leadLens, cx, tab);
  leadCover(g, report.leadCover, cx, tab + (report.leadLens == Tech::Lens::None ? 0 : 20));
  if (report.leadTitle[0]) {
    const int y = headline(g, report.leadTitle, LEAD_X, 136, headRoom, 2, 2) - 4;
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
void story(Adafruit_GFX &g, const Tech::Story &item, int x0, int x1, int bottom) {
  g.fillRect(x0, RULE_Y, x1 - x0, 3, 0);
  lensTab(g, item.lens, x0 + TAB_W / 2, RULE_Y + 1);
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
}  // namespace

void draw(Adafruit_GFX &g, const Tech::Report &report, Sport::Problem problem, int64_t now,
          int offset, const char *page, int qrScale, bool qrAlways) {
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
  if (report.mood) mood(g, report, 360);
  if (report.next[0]) {
    char next[Tech::WHEN + 12];
    snprintf(next, sizeof(next), "Next %s", report.next);
    text(g, next, RIGHT, 86, FreeSans9pt7b, true);
  }
  const int code = report.qr || qrAlways ? qr(nullptr, page, 0, 0, qrScale) : 0;
  if (code) qr(&g, page, RIGHT, QR_BOTTOM, qrScale);
  lead(g, report, code);

  // Without a takeaway (AUTO) the stories use the room down to the footer.
  const int bottom = report.take[0] ? TAKE_RULE_Y : NO_TAKE_BOTTOM;
  g.fillRect(MID - 1, RULE_Y, 2, bottom - RULE_Y - 6, 0);
  story(g, report.story[0], LEFT, MID - 6, bottom);
  story(g, report.story[1], MID + 8, RIGHT, bottom);

  if (report.take[0]) {
    g.fillRect(LEFT, TAKE_RULE_Y, RIGHT - LEFT, 2, 0);
    x = badge(g, "TAKEAWAY", LEFT, 468, true) + 10;
    const int room = RIGHT - x;
    if (width(g, report.take, FreeSans18pt7b) <= room) text(g, report.take, x, 491, FreeSans18pt7b);
    else ellipsis(g, report.take, x, 489, room, FreeSans12pt7b);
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
