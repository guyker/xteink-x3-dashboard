#include "sport_view.h"

#include <string.h>
#include "sport_digits.h"

namespace SportView {
namespace {
constexpr int16_t LEFT = 28, RIGHT = 764;
constexpr int16_t TILE_TOP = 176, TILE_HEIGHT = 226, TILE_WIDTH = 228, TILE_GAP = 26;
constexpr int16_t STRIP_TOP = 438, STRIP_BOTTOM = 454;

enum class Align : uint8_t { Left, Center, Right };

int16_t width(Adafruit_GFX &g, const GFXfont *font, const char *text) {
  int16_t x1, y1;
  uint16_t w, h;
  g.setFont(font);
  g.setTextSize(1);
  g.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  return static_cast<int16_t>(w);
}

void text(Adafruit_GFX &g, const GFXfont *font, int16_t x, int16_t y, const char *value,
          Align align = Align::Left, uint16_t color = 0) {
  const int16_t w = width(g, font, value);
  if (align == Align::Center) x -= w / 2;
  else if (align == Align::Right) x -= w;
  g.setTextColor(color);
  g.setCursor(x, y);
  g.print(value);
}

// Copies `value` into `out`, cut with "..." so it fits in `room` pixels.
void fitted(Adafruit_GFX &g, const GFXfont *font, const char *value, int16_t room, char *out,
            size_t size) {
  snprintf(out, size, "%s", value);
  size_t length = strlen(out);
  while (length > 0 && width(g, font, out) > room) {
    length--;
    while (length > 0 && out[length - 1] == ' ') length--;
    if (length + 4 > size) continue;
    memcpy(out + length, "...", 4);
  }
}

// The first font of `fonts` that fits `value` in `room`, else the last one cut.
const GFXfont *fit(Adafruit_GFX &g, const GFXfont *first, const GFXfont *second,
                   const char *value, int16_t room, char *out, size_t size) {
  if (width(g, first, value) <= room) {
    snprintf(out, size, "%s", value);
    return first;
  }
  fitted(g, second, value, room, out, size);
  return second;
}

bool patternInk(Sport::Surface surface, int16_t x, int16_t y) {
  switch (surface) {
    case Sport::Surface::Hard: return true;
    case Sport::Surface::Clay: return (x + y) % 6 < 2;
    case Sport::Surface::Grass: return x % 3 == 0 && y % 3 == 0;
    case Sport::Surface::Indoor: return x % 6 < 2;
    default: return false;
  }
}

void pattern(Adafruit_GFX &g, int16_t x, int16_t y, int16_t w, int16_t h,
             Sport::Surface surface) {
  for (int16_t py = y; py < y + h; py++)
    for (int16_t px = x; px < x + w; px++)
      if (patternInk(surface, px, py)) g.drawPixel(px, py, 0);
  g.drawRect(x, y, w, h, 0);
}

// A small tennis court seen from above, filled with the surface pattern:
// side and service lines (white on a solid surface), and the net.
void drawCourt(Adafruit_GFX &g, int16_t x, int16_t y, Sport::Surface surface) {
  constexpr int16_t w = 56, h = 36;
  pattern(g, x, y, w, h, surface);
  g.drawRect(x + 1, y + 1, w - 2, h - 2, 0);
  const uint16_t line = surface == Sport::Surface::Hard ? 1 : 0;
  g.drawRect(x + 4, y + 5, w - 8, h - 10, line);
  g.drawFastVLine(x + 15, y + 5, h - 10, line);
  g.drawFastVLine(x + w - 16, y + 5, h - 10, line);
  g.drawFastHLine(x + 15, y + h / 2, w - 30, line);
  const int16_t mid = x + w / 2;
  g.fillRect(mid - 2, y - 3, 5, h + 6, 1);  // The net, with a white margin.
  g.fillRect(mid - 1, y - 3, 3, h + 6, 0);
  g.fillCircle(mid, y - 3, 2, 0);
  g.fillCircle(mid, y + h + 2, 2, 0);
}

bool digitsOnly(const char *value) {
  if (!*value) return false;
  for (const char *c = value; *c; c++)
    if (!strchr("#%+-0123456789", *c)) return false;
  return true;
}

void tileFrame(Adafruit_GFX &g, int16_t x, const Fonts &fonts, const char *title) {
  g.drawRect(x, TILE_TOP, TILE_WIDTH, TILE_HEIGHT, 0);
  g.drawRect(x + 1, TILE_TOP + 1, TILE_WIDTH - 2, TILE_HEIGHT - 2, 0);
  text(g, fonts.smallBold, x + 14, TILE_TOP + 26, title);
}

void drawEventTile(Adafruit_GFX &g, int16_t x, const Sport::Report &report, const Fonts &fonts,
                   int64_t now, int offset) {
  const Sport::EventTile &e = report.event;
  tileFrame(g, x, fonts, e.title[0] ? e.title : "NEXT");
  const int16_t left = x + 14, room = TILE_WIDTH - 28;
  char line[Sport::LINE + 4];
  drawCourt(g, left, TILE_TOP + 42, e.surface);
  const int16_t nameLeft = left + 64, nameRoom = x + TILE_WIDTH - 8 - nameLeft;
  const GFXfont *nameFont =
      fit(g, fonts.bodyBold, fonts.smallBold, e.name, nameRoom, line, sizeof(line));
  text(g, nameFont, nameLeft, TILE_TOP + 60, line);
  fitted(g, fonts.small, e.sub, nameRoom, line, sizeof(line));
  text(g, fonts.small, nameLeft, TILE_TOP + 82, line);

  char big[16];
  const char *detail = e.round;
  char countdown[Sport::LINE];
  if (e.matchUtc > 0 && e.match[0]) {
    Sport::clockLabel(e.matchUtc, offset, big, sizeof(big));
  } else if (e.startDay >= 0) {
    Sport::dateLabel(e.startDay, big, sizeof(big));
    if (now > 0) {
      Sport::countdown(e, now, offset, countdown, sizeof(countdown));
      detail = countdown;
    }
  } else {
    snprintf(big, sizeof(big), "--");
  }
  text(g, fonts.large, left, TILE_TOP + 140, big);
  int16_t y = TILE_TOP + 168;
  if (e.matchUtc > 0 && e.match[0]) {
    const GFXfont *font = fit(g, fonts.smallBold, fonts.small, e.match, room, line, sizeof(line));
    text(g, font, left, y, line);
    y += 22;
  }
  const char *lines[] = {detail, e.more};
  for (const char *value : lines) {
    if (!value[0]) continue;
    fitted(g, fonts.small, value, room, line, sizeof(line));
    text(g, fonts.small, left, y, line);
    y += 22;
  }
}

void drawInfoTile(Adafruit_GFX &g, int16_t x, const Sport::InfoTile &tile, const Fonts &fonts) {
  tileFrame(g, x, fonts, tile.title[0] ? tile.title : "--");
  const int16_t left = x + 14, room = TILE_WIDTH - 28;
  char line[Sport::LINE + 4];
  const char *big = tile.big[0] ? tile.big : "--";
  text(g, digitsOnly(big) ? &SportDigits : fonts.large, left, TILE_TOP + 122, big);
  const GFXfont *font =
      fit(g, fonts.bodyBold, fonts.smallBold, tile.line, room, line, sizeof(line));
  text(g, font, left, TILE_TOP + 160, line);
  fitted(g, fonts.small, tile.detail, room, line, sizeof(line));
  text(g, fonts.small, left, TILE_TOP + 186, line);
}

// The story in up to two lines of the heading font, the second cut with "...".
void drawStory(Adafruit_GFX &g, const char *story, const Fonts &fonts) {
  text(g, fonts.smallBold, LEFT, 82, "TOP STORY");
  const int16_t room = RIGHT - LEFT;
  char first[Sport::STORY] = "";
  const char *rest = story;
  // Longest run of whole words that fits on the first line.
  for (const char *end = story;;) {
    const char *next = strchr(end, ' ');
    const size_t length = next ? next - story : strlen(story);
    char candidate[Sport::STORY];
    snprintf(candidate, sizeof(candidate), "%.*s", static_cast<int>(length), story);
    if (width(g, fonts.heading, candidate) > room) break;
    snprintf(first, sizeof(first), "%s", candidate);
    rest = next ? next + 1 : story + length;
    if (!next) break;
    end = next + 1;
  }
  if (!first[0]) {  // A single word too long for a line.
    char line[Sport::STORY + 4];
    fitted(g, fonts.heading, story, room, line, sizeof(line));
    text(g, fonts.heading, LEFT, 118, line);
    return;
  }
  text(g, fonts.heading, LEFT, 118, first);
  if (*rest) {
    char line[Sport::STORY + 4];
    fitted(g, fonts.heading, rest, room, line, sizeof(line));
    text(g, fonts.heading, LEFT, 154, line);
  }
}

int16_t stripX(uint16_t day, int yearDays) {
  return LEFT + static_cast<int32_t>(RIGHT - LEFT) * (day - 1) / yearDays;
}

void drawStrip(Adafruit_GFX &g, const Sport::Report &report, const Fonts &fonts, int64_t now,
               int offset) {
  const int yearDays = Sport::leapYear(report.year) ? 366 : 365;
  g.drawRect(LEFT, STRIP_TOP, RIGHT - LEFT, STRIP_BOTTOM - STRIP_TOP, 0);
  for (uint8_t i = 0; i < report.segmentCount; i++) {
    const Sport::Segment &s = report.segments[i];
    const int16_t x0 = stripX(s.from, yearDays), x1 = stripX(s.to + 1, yearDays);
    pattern(g, x0, STRIP_TOP, x1 - x0, STRIP_BOTTOM - STRIP_TOP, s.surface);
  }
  for (uint8_t i = 0; i < report.markerCount; i++) {
    const int16_t x = stripX(report.markers[i].day, yearDays);
    g.fillTriangle(x - 5, STRIP_TOP - 9, x + 5, STRIP_TOP - 9, x, STRIP_TOP - 2, 0);
    text(g, fonts.small, x, STRIP_TOP - 13, report.markers[i].label, Align::Center);
  }
  static const char months[] = "JFMAMJJASOND";
  static const uint16_t firstDay[] = {1, 32, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335};
  for (uint8_t m = 0; m < 12; m++) {
    const uint16_t next = m < 11 ? firstDay[m + 1] : yearDays + 1;
    const char letter[2] = {months[m], '\0'};
    text(g, fonts.small, (stripX(firstDay[m], yearDays) + stripX(next, yearDays)) / 2,
         STRIP_BOTTOM + 22, letter, Align::Center);
  }
  if (now <= 0) return;
  int year;
  const int day = Sport::dayOfYear(Sport::localDay(now, offset), year);
  if (year != report.year) return;  // A new year before the next digest arrives.
  const int16_t x = stripX(static_cast<uint16_t>(day), yearDays);
  g.fillRect(x - 3, STRIP_TOP - 4, 7, STRIP_BOTTOM - STRIP_TOP + 8, 1);
  g.drawRect(x - 3, STRIP_TOP - 4, 7, STRIP_BOTTOM - STRIP_TOP + 8, 0);
  g.fillTriangle(x - 7, STRIP_BOTTOM + 12, x + 7, STRIP_BOTTOM + 12, x, STRIP_BOTTOM + 4, 0);
}

void drawFreshness(Adafruit_GFX &g, const Sport::Report &report, const Fonts &fonts,
                   int64_t now, int offset) {
  if (report.fetchedAt <= 0) return;
  char when[24], label[48];
  Sport::clockLabel(report.fetchedAt, offset, when, sizeof(when));
  if (now > 0 && Sport::stale(now, report.fetchedAt)) {
    char date[12];
    Sport::dateLabel(Sport::localDay(report.fetchedAt, offset), date, sizeof(date));
    snprintf(label, sizeof(label), "OLD DATA - %s %s", date, when);
    text(g, fonts.smallBold, RIGHT, 512, label, Align::Right);
  } else {
    snprintf(label, sizeof(label), "ESPN data, updated %s", when);
    text(g, fonts.small, RIGHT, 512, label, Align::Right);
  }
}
}  // namespace

void draw(Adafruit_GFX &g, const Sport::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now, int offset) {
  g.setTextWrap(false);
  if (!report.available) {
    const char *headline, *hint;
    Sport::problemText(problem, headline, hint);
    text(g, fonts.heading, 396, 240, headline, Align::Center);
    text(g, fonts.small, 396, 280, hint, Align::Center);
    return;
  }
  drawStory(g, report.story, fonts);
  drawEventTile(g, LEFT, report, fonts, now, offset);
  drawInfoTile(g, LEFT + TILE_WIDTH + TILE_GAP, report.pick, fonts);
  drawInfoTile(g, LEFT + 2 * (TILE_WIDTH + TILE_GAP), report.extra, fonts);
  if (report.segmentCount) drawStrip(g, report, fonts, now, offset);
  drawFreshness(g, report, fonts, now, offset);
}
}  // namespace SportView
