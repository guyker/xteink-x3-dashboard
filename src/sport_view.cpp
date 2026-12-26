#include "sport_view.h"

#include <stdio.h>
#include <string.h>
#include "sport_digits.h"

namespace SportView {
namespace {
// Layout of the 792 x 528 canvas below the shared header (rule at y 50).
constexpr int16_t LEFT = 28, RIGHT = 764;
constexpr int16_t STORY_FIRST = 92, STORY_SECOND = 128;
constexpr int16_t TILE_TOP = 148, TILE_HEIGHT = 232, TILE_WIDTH = 228, TILE_GAP = 26;
constexpr int16_t PAD = 14, ROOM = TILE_WIDTH - 2 * PAD;
constexpr int16_t STRIP_TOP = 420, STRIP_BOTTOM = 436, TAG_BASELINE = 468;
constexpr int16_t NOTE_BASELINE = 510;
constexpr int16_t COURT_W = 56, COURT_H = 36;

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

// `first` if `value` fits in `room` with it, else `second`, cut if needed.
const GFXfont *fit(Adafruit_GFX &g, const GFXfont *first, const GFXfont *second,
                   const char *value, int16_t room, char *out, size_t size) {
  if (width(g, first, value) <= room) {
    snprintf(out, size, "%s", value);
    return first;
  }
  fitted(g, second, value, room, out, size);
  return second;
}

// Splits `value` at the last space that lets the first part fit in `room`;
// the rest goes to `second` (cut if needed). Returns the number of lines.
int wrap(Adafruit_GFX &g, const GFXfont *font, const char *value, int16_t room, char *first,
         char *second, size_t size) {
  second[0] = '\0';
  if (width(g, font, value) <= room) {
    snprintf(first, size, "%s", value);
    return 1;
  }
  for (const char *space = strrchr(value, ' '); space; ) {
    snprintf(first, size, "%.*s", static_cast<int>(space - value), value);
    if (width(g, font, first) <= room) {
      fitted(g, font, space + 1, room, second, size);
      return 2;
    }
    const char *previous = nullptr;
    for (const char *c = value; c < space; c++)
      if (*c == ' ') previous = c;
    space = previous;
  }
  fitted(g, font, value, room, first, size);
  return 1;
}

bool digitsOnly(const char *value) {
  if (!*value) return false;
  for (const char *c = value; *c; c++)
    if (!strchr("#%+-0123456789", *c)) return false;
  return true;
}

const GFXfont *bigFont(const char *value, const Fonts &fonts) {
  return digitsOnly(value) ? &SportDigits : fonts.large;
}

// "10,350".
void withCommas(uint32_t value, char *out, size_t size) {
  if (value >= 1000) snprintf(out, size, "%lu,%03lu", static_cast<unsigned long>(value / 1000),
                              static_cast<unsigned long>(value % 1000));
  else snprintf(out, size, "%lu", static_cast<unsigned long>(value));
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
  constexpr int16_t w = COURT_W, h = COURT_H;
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

void tileFrame(Adafruit_GFX &g, int16_t x, const Fonts &fonts, const char *title) {
  g.drawRect(x, TILE_TOP, TILE_WIDTH, TILE_HEIGHT, 0);
  g.drawRect(x + 1, TILE_TOP + 1, TILE_WIDTH - 2, TILE_HEIGHT - 2, 0);
  char line[Sport::TITLE + 4];
  fitted(g, fonts.bold, title, ROOM, line, sizeof(line));
  text(g, fonts.bold, x + PAD, TILE_TOP + 26, line);
}

// Tile 1: name, category or Grand Slam progress, a big date, time or live
// score with the court, then up to three lines: the match (on two lines if
// long), the round or countdown, the defending champion and other events.
void drawEventTile(Adafruit_GFX &g, int16_t x, const Sport::Report &report, const Fonts &fonts,
                   int64_t now, int offset) {
  const Sport::EventTile &e = report.event;
  tileFrame(g, x, fonts, e.title[0] ? e.title : "NEXT");
  const int16_t left = x + PAD;
  char line[Sport::LINE + 8];
  const GFXfont *nameFont = fit(g, fonts.heading, fonts.bold, e.name, ROOM, line, sizeof(line));
  text(g, nameFont, left, TILE_TOP + 60, line);
  if (e.total > 0) {
    char count[16];
    snprintf(count, sizeof(count), "%u left", static_cast<unsigned>(e.left));
    const int16_t countWidth = width(g, fonts.text, count);
    const int16_t barWidth = ROOM - countWidth - 10, barTop = TILE_TOP + 72;
    g.drawRect(left, barTop, barWidth, 14, 0);
    const int16_t played = static_cast<int16_t>(
        static_cast<int32_t>(barWidth - 4) * (e.total - e.left) / e.total);
    g.fillRect(left + 2, barTop + 2, played, 10, 0);
    text(g, fonts.text, x + TILE_WIDTH - PAD, TILE_TOP + 86, count, Align::Right);
  } else if (e.sub[0]) {
    fitted(g, fonts.text, e.sub, ROOM, line, sizeof(line));
    text(g, fonts.text, left, TILE_TOP + 86, line);
  }

  char big[24];
  char detail[Sport::LINE + 16];
  snprintf(detail, sizeof(detail), "%s", e.round);
  const bool match = e.matchUtc > 0 && e.match[0];
  if (match && e.score[0]) {
    snprintf(big, sizeof(big), "%s", e.score);
    char when[8];
    Sport::clockLabel(report.generated, offset, when, sizeof(when));
    snprintf(detail, sizeof(detail), "%s at %s", e.round, when);
  } else if (match) {
    Sport::clockLabel(e.matchUtc, offset, big, sizeof(big));
  } else if (e.startDay >= 0) {
    Sport::dateLabel(e.startDay, big, sizeof(big));
    if (now > 0) Sport::countdown(e, now, offset, detail, sizeof(detail));
  } else {
    snprintf(big, sizeof(big), "--");
  }
  const GFXfont *font = fit(g, fonts.large, fonts.heading, big, ROOM, line, sizeof(line));
  text(g, font, left, TILE_TOP + 138, line);
  if (width(g, font, line) + 12 + COURT_W <= ROOM)
    drawCourt(g, x + TILE_WIDTH - PAD - COURT_W, TILE_TOP + 104, e.surface);

  struct Row {
    const GFXfont *font;
    char text[Sport::LINE + 16];
  };
  Row rows[5];
  uint8_t count = 0;
  auto add = [&](const GFXfont *rowFont, const char *value) {
    if (!value[0] || count >= 5) return;
    fitted(g, rowFont, value, ROOM, rows[count].text, sizeof(rows[count].text));
    rows[count++].font = rowFont;
  };
  if (match) {
    const char *versus = strstr(e.match, " v ");
    if (width(g, fonts.bold, e.match) <= ROOM || !versus) {
      add(fonts.bold, e.match);
    } else {
      // "[18] Davidovich Fokina" and "v Tien [25]", without seeds if needed.
      char first[Sport::LINE], second[Sport::LINE];
      snprintf(first, sizeof(first), "%.*s", static_cast<int>(versus - e.match), e.match);
      snprintf(second, sizeof(second), "%s", versus + 1);
      char *seed = strchr(first, ']');
      if (first[0] == '[' && seed && width(g, fonts.bold, first) > ROOM)
        memmove(first, seed + 2, strlen(seed + 2) + 1);
      seed = strrchr(second, '[');
      if (seed && seed > second && width(g, fonts.bold, second) > ROOM) seed[-1] = '\0';
      add(fonts.bold, first);
      add(fonts.bold, second);
    }
  }
  add(fonts.text, detail);
  if (e.champion[0]) {
    // "Defending: Medvedev", shortened to "Champ: ..." (cut if still too long).
    char champion[Sport::NAME + 16];
    snprintf(champion, sizeof(champion), "Defending: %s", e.champion);
    if (width(g, fonts.text, champion) > ROOM)
      snprintf(champion, sizeof(champion), "Champ: %s", e.champion);
    add(fonts.text, champion);
  }
  if (e.more[0]) {
    // "+ Auckland, Hong Kong" becomes "+ Auckland, 1 more" when it is too long.
    char more[Sport::LINE + 16];
    snprintf(more, sizeof(more), "%s", e.more);
    int items = 1;
    for (const char *c = e.more; (c = strstr(c, ", ")); c += 2) items++;
    for (int kept = items - 1; kept >= 1 && width(g, fonts.text, more) > ROOM; kept--) {
      const char *cut = e.more;
      for (int i = 0; i < kept; i++) cut = strstr(cut, ", ") + (i + 1 < kept ? 2 : 0);
      snprintf(more, sizeof(more), "%.*s, %d more", static_cast<int>(cut - e.more), e.more,
               items - kept);
    }
    add(fonts.text, more);
  }
  for (uint8_t i = 0; i < count && i < 3; i++)
    text(g, rows[i].font, left, TILE_TOP + 164 + 25 * i, rows[i].text);
}

// Tiles 2 and 3: big value, a line, a detail and up to two foot lines.
void drawInfoTile(Adafruit_GFX &g, int16_t x, const Sport::InfoTile &tile, const Fonts &fonts) {
  tileFrame(g, x, fonts, tile.title[0] ? tile.title : "--");
  const int16_t left = x + PAD;
  char line[Sport::LINE + 8];
  const char *big = tile.big[0] ? tile.big : "--";
  text(g, bigFont(big, fonts), left, TILE_TOP + 90, big);
  const GFXfont *font = fit(g, fonts.heading, fonts.bold, tile.line, ROOM, line, sizeof(line));
  text(g, font, left, TILE_TOP + 128, line);
  fitted(g, fonts.text, tile.detail, ROOM, line, sizeof(line));
  text(g, fonts.text, left, TILE_TOP + 158, line);
  char second[Sport::LINE + 8];
  const int lines = wrap(g, fonts.text, tile.foot, ROOM, line, second, sizeof(line));
  text(g, fonts.text, left, TILE_TOP + 186, line);
  if (lines > 1) text(g, fonts.text, left, TILE_TOP + 212, second);
}

// An up or down triangle with the change, beside the big percentage.
void drawTrend(Adafruit_GFX &g, int16_t x, int16_t baseline, int8_t trend, const Fonts &fonts) {
  const int16_t mid = baseline - 22;
  if (trend > 0) g.fillTriangle(x, mid + 7, x + 16, mid + 7, x + 8, mid - 8, 0);
  else g.fillTriangle(x, mid - 7, x + 16, mid - 7, x + 8, mid + 8, 0);
  char value[8];
  snprintf(value, sizeof(value), "%d", trend > 0 ? trend : -trend);
  text(g, fonts.heading, x + 20, mid + 12, value);
}

// Tile 2 with title chances: the favourite's chance and trend, three bars
// scaled to the favourite, and the path to the title.
void drawPickTile(Adafruit_GFX &g, int16_t x, const Sport::Report &report, const Fonts &fonts) {
  const Sport::InfoTile &tile = report.pick;
  if (report.barCount < 2) {
    drawInfoTile(g, x, tile, fonts);
    return;
  }
  tileFrame(g, x, fonts, tile.title[0] ? tile.title : "PICK");
  const int16_t left = x + PAD, right = x + TILE_WIDTH - PAD;
  const char *big = tile.big[0] ? tile.big : "--";
  const GFXfont *font = bigFont(big, fonts);
  text(g, font, left, TILE_TOP + 84, big);
  if (report.trend) drawTrend(g, left + width(g, font, big) + 12, TILE_TOP + 84, report.trend, fonts);
  const uint8_t most = report.bars[0].percent > 0 ? report.bars[0].percent : 1;
  char line[Sport::LABEL + 8], percent[8];
  for (uint8_t i = 0; i < report.barCount; i++) {
    const Sport::Bar &bar = report.bars[i];
    const int16_t y = TILE_TOP + 114 + 32 * i;
    const GFXfont *nameFont = i == 0 ? fonts.bold : fonts.text;
    snprintf(percent, sizeof(percent), "%u%%", static_cast<unsigned>(bar.percent));
    text(g, nameFont, right, y, percent, Align::Right);
    fitted(g, nameFont, bar.name, ROOM - width(g, nameFont, percent) - 8, line, sizeof(line));
    text(g, nameFont, left, y, line);
    const int16_t length = static_cast<int16_t>(static_cast<int32_t>(ROOM) * bar.percent / most);
    g.fillRect(left, y + 5, length > 2 ? length : 2, 6, 0);
  }
  char foot[Sport::LINE + 8];
  fitted(g, fonts.text, tile.foot, ROOM, foot, sizeof(foot));
  text(g, fonts.text, left, TILE_TOP + 212, foot);
}

// Tile 3 as a ladder: one rung per player with the No. 1's points and each
// other player's gap to the one above.
void drawLadder(Adafruit_GFX &g, int16_t x, const Sport::Report &report, const Fonts &fonts) {
  tileFrame(g, x, fonts, report.extra.title[0] ? report.extra.title : "TOP 4");
  constexpr int16_t ROW = 46;
  const int16_t railLeft = x + PAD, railRight = x + TILE_WIDTH - PAD, top = TILE_TOP + 40;
  const uint8_t n = report.rungCount;
  g.fillRect(railLeft, top, 3, ROW * n + 2, 0);
  g.fillRect(railRight - 3, top, 3, ROW * n + 2, 0);
  for (uint8_t i = 0; i <= n; i++) g.fillRect(railLeft, top + ROW * i, railRight - railLeft, 2, 0);
  char rank[4], value[16], line[Sport::LABEL + 8];
  for (uint8_t i = 0; i < n; i++) {
    const Sport::Rung &rung = report.rungs[i];
    const int16_t y = top + ROW * i + 31;
    if (i == 0) {
      withCommas(rung.points, value, sizeof(value));
    } else {
      const uint32_t above = report.rungs[i - 1].points;
      char gap[12];
      withCommas(above > rung.points ? above - rung.points : 0, gap, sizeof(gap));
      snprintf(value, sizeof(value), "-%s", gap);
    }
    snprintf(rank, sizeof(rank), "%u", static_cast<unsigned>(i + 1));
    const GFXfont *nameFont = i == 0 ? fonts.bold : fonts.text;
    text(g, fonts.bold, railLeft + 10, y, rank);
    text(g, nameFont, railRight - 10, y, value, Align::Right);
    const int16_t nameLeft = railLeft + 32;
    fitted(g, nameFont, rung.name, railRight - 10 - width(g, nameFont, value) - 8 - nameLeft,
           line, sizeof(line));
    text(g, nameFont, nameLeft, y, line);
  }
}

// The story in up to two lines of the heading font, the second cut with "...".
void drawStory(Adafruit_GFX &g, const char *story, const Fonts &fonts) {
  char first[Sport::STORY + 4], second[Sport::STORY + 4];
  if (wrap(g, fonts.heading, story, RIGHT - LEFT, first, second, sizeof(first)) > 1)
    text(g, fonts.heading, LEFT, STORY_SECOND, second);
  text(g, fonts.heading, LEFT, STORY_FIRST, first);
}

int16_t stripX(uint16_t day, int yearDays) {
  return LEFT + static_cast<int32_t>(RIGHT - LEFT) * (day - 1) / yearDays;
}

// The season strip: surfaces, the big events with their champions under
// them, month letters where they leave room, and today.
void drawStrip(Adafruit_GFX &g, const Sport::Report &report, const Fonts &fonts, int64_t now,
               int offset) {
  const int yearDays = Sport::leapYear(report.year) ? 366 : 365;
  g.drawRect(LEFT, STRIP_TOP, RIGHT - LEFT, STRIP_BOTTOM - STRIP_TOP, 0);
  for (uint8_t i = 0; i < report.segmentCount; i++) {
    const Sport::Segment &s = report.segments[i];
    const int16_t x0 = stripX(s.from, yearDays), x1 = stripX(s.to + 1, yearDays);
    pattern(g, x0, STRIP_TOP, x1 - x0, STRIP_BOTTOM - STRIP_TOP, s.surface);
  }
  int16_t tagLeft[Sport::MAX_MARKERS], tagRight[Sport::MAX_MARKERS];
  uint8_t tags = 0;
  for (uint8_t i = 0; i < report.markerCount; i++) {
    const Sport::Marker &m = report.markers[i];
    const int16_t x = stripX(m.day, yearDays);
    g.fillTriangle(x - 6, STRIP_TOP - 10, x + 6, STRIP_TOP - 10, x, STRIP_TOP - 2, 0);
    text(g, fonts.bold, x, STRIP_TOP - 14, m.label, Align::Center);
    if (!m.winner[0]) continue;
    const int16_t w = width(g, fonts.bold, m.winner);
    text(g, fonts.bold, x, TAG_BASELINE, m.winner, Align::Center);
    tagLeft[tags] = x - w / 2 - 6;
    tagRight[tags++] = x + w / 2 + 6;
  }
  static const char months[] = "JFMAMJJASOND";
  static const uint16_t firstDay[] = {1, 32, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335};
  for (uint8_t m = 0; m < 12; m++) {
    const uint16_t next = m < 11 ? firstDay[m + 1] : yearDays + 1;
    const char letter[2] = {months[m], '\0'};
    const int16_t x = (stripX(firstDay[m], yearDays) + stripX(next, yearDays)) / 2;
    const int16_t half = width(g, fonts.text, letter) / 2;
    bool free = true;
    for (uint8_t t = 0; t < tags; t++)
      if (x + half > tagLeft[t] && x - half < tagRight[t]) free = false;
    if (free) text(g, fonts.text, x, TAG_BASELINE, letter, Align::Center);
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

// Bottom line: the note on the left, the data's age on the right.
void drawFooter(Adafruit_GFX &g, const Sport::Report &report, const Fonts &fonts, int64_t now,
                int offset) {
  int16_t noteRight = RIGHT;
  if (report.fetchedAt > 0) {
    char when[8], label[40];
    Sport::clockLabel(report.fetchedAt, offset, when, sizeof(when));
    const GFXfont *font = fonts.text;
    if (now > 0 && Sport::stale(now, report.fetchedAt)) {
      char date[12];
      Sport::dateLabel(Sport::localDay(report.fetchedAt, offset), date, sizeof(date));
      snprintf(label, sizeof(label), "OLD DATA - %s %s", date, when);
      font = fonts.bold;
    } else {
      snprintf(label, sizeof(label), "Updated %s", when);
    }
    text(g, font, RIGHT, NOTE_BASELINE, label, Align::Right);
    noteRight = RIGHT - width(g, font, label) - 24;
  }
  if (!report.note[0]) return;
  char line[Sport::NOTE + 4];
  fitted(g, fonts.text, report.note, noteRight - LEFT, line, sizeof(line));
  text(g, fonts.text, LEFT, NOTE_BASELINE, line);
}
}  // namespace

void draw(Adafruit_GFX &g, const Sport::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now, int offset) {
  g.setTextWrap(false);
  if (!report.available) {
    const char *headline, *hint;
    Sport::problemText(problem, headline, hint);
    text(g, fonts.heading, 396, 240, headline, Align::Center);
    text(g, fonts.text, 396, 284, hint, Align::Center);
    return;
  }
  drawStory(g, report.story, fonts);
  drawEventTile(g, LEFT, report, fonts, now, offset);
  drawPickTile(g, LEFT + TILE_WIDTH + TILE_GAP, report, fonts);
  const int16_t third = LEFT + 2 * (TILE_WIDTH + TILE_GAP);
  if (report.rungCount >= 2) drawLadder(g, third, report, fonts);
  else drawInfoTile(g, third, report.extra, fonts);
  if (report.segmentCount) drawStrip(g, report, fonts, now, offset);
  drawFooter(g, report, fonts, now, offset);
}
}  // namespace SportView
