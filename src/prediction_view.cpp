// Prediction Markets view: "Hot now" rows, then "For you" topic rows, each with
// a topic icon, the question (or a one-winner event's leading outcomes), Yes
// midpoint, bid-ask, time left, 24-hour move and trading, and a narrow price
// chart with the hot reason above it. The row with the day's biggest move is
// inverted.
#include "prediction_view.h"
#include "schedule.h"
#include "device_profile_generated.h"
#include "fonts.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace PredictionView {
namespace {
constexpr int LEFT = 28, RIGHT = 764, TEXT_X = 96, TEXT_ROOM = 446;
constexpr int ROW_H = 100, HEADER_H = 22;
constexpr int BIG_MOVE = 1000, INVERT_MOVE = 500;

void text(Adafruit_GFX &g, const char *s, int x, int y, const GFXfont &font,
          bool right = false, uint16_t color = 0) {
  g.setFont(&font);
  g.setTextSize(1);
  int16_t left, top;
  uint16_t w, h;
  if (right) {
    g.getTextBounds(s, 0, 0, &left, &top, &w, &h);
    x -= left + w;
  }
  g.setTextColor(color);
  g.setCursor(x, y);
  g.print(s);
}

int width(Adafruit_GFX &g, const char *s, const GFXfont &font) {
  int16_t left, top;
  uint16_t w, h;
  g.setTextSize(1);
  g.setFont(&font);
  g.getTextBounds(s, 0, 0, &left, &top, &w, &h);
  return left + w;
}

void centered(Adafruit_GFX &g, const char *s, int cx, int y, const GFXfont &font,
              uint16_t color) {
  text(g, s, cx - width(g, s, font) / 2, y, font, false, color);
}

void ellipsis(Adafruit_GFX &g, const char *s, int x, int y, int room, const GFXfont &font,
              uint16_t color) {
  char line[Prediction::TITLE + 4];
  size_t n = strlen(s);
  snprintf(line, sizeof(line), "%s", s);
  if (width(g, line, font) > room) {
    do {
      memcpy(line + --n, "...", 4);
    } while (n && width(g, line, font) > room);
  }
  text(g, line, x, y, font, false, color);
}

// Two lines, broken at a space; the second ends in "..." when it overflows.
void question(Adafruit_GFX &g, const char *s, int x, int y, int room, uint16_t color) {
  char line[Prediction::TITLE];
  snprintf(line, sizeof(line), "%s", s);
  size_t split = strlen(line);
  while (split && width(g, line, FreeSansBold12pt7b) > room) {
    do { --split; } while (split && s[split] != ' ');
    line[split] = '\0';
  }
  if (!split) {
    ellipsis(g, s, x, y, room, FreeSansBold12pt7b, color);
    return;
  }
  text(g, line, x, y, FreeSansBold12pt7b, false, color);
  if (s[split]) ellipsis(g, s + split + 1, x, y + 26, room, FreeSansBold12pt7b, color);
}

// Hundredths of a percentage point as "32", "4.5" or "0.25".
void decimal(unsigned price, char *out, size_t size) {
  if (price % 10)
    snprintf(out, size, "%u.%02u", price / 100, price % 100);
  else if (price % 100)
    snprintf(out, size, "%u.%u", price / 100, price / 10 % 10);
  else
    snprintf(out, size, "%u", price / 100);
}

void percent(unsigned price, char *out, size_t size) {
  if (price < 1000) decimal((price + 5) / 10 * 10, out, size);
  else snprintf(out, size, "%u", (price + 50) / 100);
  strncat(out, "%", size - strlen(out) - 1);
}

// Time left, counted in US Eastern days: venues close markets at the end of an
// Eastern day (already the next day in Israel), matching the question's date.
// `now` is the digest's time, which is at most a few hours old and, unlike the
// device clock, never wrong after a bad sync.
void timeLeft(uint32_t end, int64_t now, char *out, size_t size) {
  constexpr int EASTERN = -300;
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const int32_t day = Sport::localDay(end, EASTERN);
  if (now > 0) {
    const int32_t days = day - Sport::localDay(now, EASTERN);
    if (days <= 0) snprintf(out, size, "ends today");
    else if (days == 1) snprintf(out, size, "ends tomorrow");
    else if (days < 100) snprintf(out, size, "in %d days", static_cast<int>(days));
    else {
      int year, month, date;
      Sport::civilFromDays(day, year, month, date);
      snprintf(out, size, "ends %.3s %d", months + (month - 1) * 3, year);
    }
    return;
  }
  char date[12];
  Sport::dateLabel(day, date, sizeof(date));
  snprintf(out, size, "ends %s", date);
}

// "$850", "$71K", "$1.2M".
void dollars(uint32_t value, char *out, size_t size) {
  const unsigned long v = value;
  if (v >= 9950000) snprintf(out, size, "$%luM", (v + 500000) / 1000000);
  else if (v >= 999500) snprintf(out, size, "$%lu.%luM", (v + 50000) / 1000000,
                                 (v + 50000) / 100000 % 10);
  else if (v >= 1000) snprintf(out, size, "$%luK", (v + 500) / 1000);
  else snprintf(out, size, "$%lu", v);
}

// The 24-hour move, or false unless both ends of the window have a sample.
bool move(const Prediction::Quote &row, int &value) {
  if (!row.hasHistory) return false;
  const uint16_t first = row.history[0], last = row.history[Prediction::POINTS - 1];
  if (first == Prediction::MISSING || last == Prediction::MISSING) return false;
  value = static_cast<int>(last) - first;
  return true;
}

void header(Adafruit_GFX &g, const char *label, int y) {
  text(g, label, LEFT, y + 15, FreeSansBold9pt7b);
  const int x = LEFT + width(g, label, FreeSansBold9pt7b) + 10;
  g.fillRect(x, y + 9, RIGHT - x, 2, 0);
}

void thick(Adafruit_GFX &g, int x0, int y0, int x1, int y1, uint16_t c) {
  for (int dx = 0; dx < 2; dx++)
    for (int dy = 0; dy < 2; dy++) g.drawLine(x0 + dx, y0 + dy, x1 + dx, y1 + dy, c);
}

// Monochrome topic icons, about 30 px, centered on (cx, cy) in color c.
void icon(Adafruit_GFX &g, uint8_t topic, int cx, int cy, uint16_t c, uint16_t bg) {
  switch (topic) {
    case 1:  // Star of David: Israel and the Middle East.
      thick(g, cx, cy - 15, cx - 13, cy + 7, c);
      thick(g, cx - 13, cy + 7, cx + 13, cy + 7, c);
      thick(g, cx + 13, cy + 7, cx, cy - 15, c);
      thick(g, cx, cy + 15, cx - 13, cy - 7, c);
      thick(g, cx - 13, cy - 7, cx + 13, cy - 7, c);
      thick(g, cx + 13, cy - 7, cx, cy + 15, c);
      break;
    case 2: {  // Globe: geopolitics.
      g.drawCircle(cx, cy, 14, c);
      g.drawCircle(cx, cy, 13, c);
      g.drawFastHLine(cx - 13, cy, 27, c);
      g.drawFastHLine(cx - 11, cy - 7, 23, c);
      g.drawFastHLine(cx - 11, cy + 7, 23, c);
      g.drawFastVLine(cx, cy - 13, 27, c);
      int px = cx, py = cy - 13;
      for (int a = -12; a <= 12; a += 3) {
        // Meridian ellipse, 7 x 13 px, drawn on both sides of the center line.
        const int x = cx + static_cast<int>(7.0f * sqrtf(1.0f - a * a / 169.0f) + 0.5f);
        const int y = cy + a;
        g.drawLine(px, py, x, y, c);
        g.drawLine(2 * cx - px, py, 2 * cx - x, y, c);
        px = x;
        py = y;
      }
      g.drawLine(px, py, cx, cy + 13, c);
      g.drawLine(2 * cx - px, py, cx, cy + 13, c);
      break;
    }
    case 3:  // Bank: the Fed, rates and inflation.
      g.fillTriangle(cx - 15, cy - 6, cx + 15, cy - 6, cx, cy - 15, c);
      for (int x = -12; x <= 9; x += 7) g.fillRect(cx + x, cy - 3, 3, 11, c);
      g.fillRect(cx - 15, cy + 10, 31, 4, c);
      break;
    case 4:  // Rising chart: economy and stocks.
      g.fillRect(cx - 14, cy - 14, 2, 28, c);
      g.fillRect(cx - 14, cy + 12, 28, 2, c);
      thick(g, cx - 9, cy + 7, cx - 3, cy - 1, c);
      thick(g, cx - 3, cy - 1, cx + 2, cy + 4, c);
      thick(g, cx + 2, cy + 4, cx + 10, cy - 7, c);
      g.fillTriangle(cx + 6, cy - 11, cx + 14, cy - 12, cx + 13, cy - 4, c);
      break;
    case 5:  // Chip: AI and tech.
      g.fillRoundRect(cx - 10, cy - 10, 21, 21, 3, c);
      g.fillRect(cx - 5, cy - 5, 11, 11, bg);
      g.fillRect(cx - 3, cy - 3, 7, 7, c);
      for (int k = -6; k <= 6; k += 6) {
        g.fillRect(cx + k, cy - 15, 2, 5, c);
        g.fillRect(cx + k, cy + 11, 2, 5, c);
        g.fillRect(cx - 15, cy + k, 5, 2, c);
        g.fillRect(cx + 11, cy + k, 5, 2, c);
      }
      break;
    default:  // Flame: a hot market outside the configured topics.
      g.fillCircle(cx, cy + 5, 9, c);
      g.fillTriangle(cx - 9, cy + 4, cx + 9, cy + 4, cx + 3, cy - 15, c);
      g.fillTriangle(cx - 9, cy + 2, cx - 2, cy + 2, cx - 7, cy - 6, c);
      g.fillCircle(cx, cy + 8, 4, bg);
      break;
  }
}

// Hot reasons, 14 px high, with their top-left corner at (x, y): a bolt for a
// big move, rising bars for heavy trading.
void bolt(Adafruit_GFX &g, int x, int y, uint16_t c) {
  g.fillTriangle(x + 7, y, x + 1, y + 8, x + 7, y + 8, c);
  g.fillTriangle(x + 5, y + 6, x + 11, y + 6, x + 4, y + 14, c);
}

void bars(Adafruit_GFX &g, int x, int y, uint16_t c) {
  g.fillRect(x, y + 9, 3, 5, c);
  g.fillRect(x + 5, y + 5, 3, 9, c);
  g.fillRect(x + 10, y, 3, 14, c);
}

void sparkline(Adafruit_GFX &g, const Prediction::Quote &row, int left, int right, int top,
               int bottom, uint16_t ink) {
  int low = Prediction::FULL_PRICE, high = 0;
  for (uint16_t point : row.history) {
    if (point == Prediction::MISSING) continue;
    if (point < low) low = point;
    if (point > high) high = point;
  }
  // At least ten points of scale, so a one-point wobble stays small.
  if (high - low < 1000) {
    const int middle = (high + low) / 2;
    low = middle - 500;
    high = middle + 500;
  }
  for (int x = left; x < right; x += 6) g.drawPixel(x, bottom, ink);
  int xPrev = -1, yPrev = 0;
  for (size_t i = 0; i < Prediction::POINTS; i++) {
    if (row.history[i] == Prediction::MISSING) {
      xPrev = -1;
      continue;
    }
    const int x = left + (right - left) * static_cast<int>(i) / (Prediction::POINTS - 1);
    const int y = bottom - (row.history[i] - low) * (bottom - top) / (high - low);
    if (xPrev >= 0) {
      g.drawLine(xPrev, yPrev, x, y, ink);
      g.drawLine(xPrev, yPrev + 1, x, y + 1, ink);
    }
    if (i + 1 == Prediction::POINTS) g.fillCircle(x, y, 3, ink);
    xPrev = x;
    yPrev = y;
  }
}

// "6 pp" with a triangle, bold from BIG_MOVE; "flat" when unchanged.
void change(Adafruit_GFX &g, const Prediction::Quote &row, int y, uint16_t ink) {
  int value;
  if (!move(row, value)) return;
  if (abs(value) < 50) {
    text(g, "flat", RIGHT, y, FreeSans9pt7b, true, ink);
    return;
  }
  char amount[8], label[16];
  decimal(abs(value) < 1000 ? (abs(value) + 5) / 10 * 10 : (abs(value) + 50) / 100 * 100,
          amount, sizeof(amount));
  snprintf(label, sizeof(label), "%s pp", amount);
  const GFXfont &font = abs(value) >= BIG_MOVE ? FreeSansBold9pt7b : FreeSans9pt7b;
  text(g, label, RIGHT, y, font, true, ink);
  const int x = RIGHT - width(g, label, font) - 14;
  if (value > 0) g.fillTriangle(x, y - 1, x + 10, y - 1, x + 5, y - 11, ink);
  else g.fillTriangle(x, y - 11, x + 10, y - 11, x + 5, y - 1, ink);
}

void row(Adafruit_GFX &g, const Prediction::Quote &quote, bool mine, bool inverted, int top,
         int64_t now) {
  const uint16_t ink = inverted ? 1 : 0, paper = inverted ? 0 : 1;
  if (inverted) g.fillRoundRect(LEFT - 8, top - 1, RIGHT - LEFT + 16, ROW_H - 2, 6, 0);

  // Topic icon: solid for FOR YOU, outlined for HOT NOW; NEW underneath.
  constexpr int BOX = 54, BOX_H = 44;
  const int boxY = top + 4, cx = LEFT + BOX / 2, cy = boxY + BOX_H / 2;
  if (mine) g.fillRoundRect(LEFT, boxY, BOX, BOX_H, 5, ink);
  else g.drawRoundRect(LEFT, boxY, BOX, BOX_H, 5, ink);
  icon(g, quote.topic, cx, cy, mine ? paper : ink, mine ? ink : paper);
  if (quote.isNew) {
    g.fillRoundRect(LEFT + 4, top + 56, BOX - 8, 20, 4, ink);
    centered(g, "NEW", cx, top + 72, FreeSansBold9pt7b, paper);
  }

  // A one-winner event: its title, then the leader in bold and the runner-up.
  if (quote.out[0]) {
    ellipsis(g, quote.title, TEXT_X, top + 22, TEXT_ROOM, FreeSansBold12pt7b, ink);
    char leader[Prediction::LABEL + 8], price[12];
    percent(Prediction::midpoint(quote), price, sizeof(price));
    snprintf(leader, sizeof(leader), "%s %s", quote.out, price);
    text(g, leader, TEXT_X, top + 48, FreeSansBold12pt7b, false, ink);
    if (quote.alt[0]) {
      // Shorten the runner-up's label, never its price.
      percent(quote.altPrice, price + 1, sizeof(price) - 1);
      price[0] = ' ';
      int x = g.getCursorX();
      text(g, "  vs ", x, top + 48, FreeSans12pt7b, false, ink);
      x = g.getCursorX();
      const int room = TEXT_X + TEXT_ROOM - x - width(g, price, FreeSans12pt7b);
      if (room > 40) {
        ellipsis(g, quote.alt, x, top + 48, room, FreeSans12pt7b, ink);
        text(g, price, g.getCursorX(), top + 48, FreeSans12pt7b, false, ink);
      }
    }
  } else {
    question(g, quote.title, TEXT_X, top + 22, TEXT_ROOM, ink);
  }

  // Venue, time left and bid-ask in cents.
  char meta[80], bid[8], ask[8], ends[24];
  decimal(quote.bid, bid, sizeof(bid));
  decimal(quote.ask, ask, sizeof(ask));
  const char *venue = quote.venue == Prediction::Venue::Polymarket ? "Polymarket" : "Kalshi";
  if (quote.end) timeLeft(quote.end, now, ends, sizeof(ends));
  else ends[0] = '\0';
  snprintf(meta, sizeof(meta), "%s  |  %s%s%s-%sc", venue, ends, ends[0] ? "  |  " : "", bid, ask);
  text(g, meta, TEXT_X, top + 72, FreeSans9pt7b, false, ink);

  // The price; a one-winner event's carries its outcome's name above it.
  char price[12];
  percent(Prediction::midpoint(quote), price, sizeof(price));
  text(g, price, RIGHT, top + 42, FreeSansBold18pt7b, true, ink);
  if (quote.out[0]) text(g, quote.out, RIGHT, top + 13, FreeSansBold9pt7b, true, ink);

  // Narrow chart: the hot reason above it, the 24-hour trading below it.
  constexpr int L = 584, R = 652, MID = (L + R) / 2;
  if (quote.hasHistory) sparkline(g, quote, L, R, top + 24, top + 56, ink);
  if (quote.why != Prediction::Why::None) {
    const bool big = quote.why == Prediction::Why::Move;
    const char *word = big ? "move" : "busy";
    const int x = MID - (18 + width(g, word, FreeSansBold9pt7b)) / 2;
    if (big) bolt(g, x, top + 2, ink);
    else bars(g, x, top + 2, ink);
    text(g, word, x + 18, top + 15, FreeSansBold9pt7b, false, ink);
  }
  if (quote.volume) {
    char amount[12];
    dollars(quote.volume, amount, sizeof(amount));
    centered(g, amount, MID, top + 76, FreeSans9pt7b, ink);
  }
  change(g, quote, top + 70, ink);
}
}  // namespace

void draw(Adafruit_GFX &g, const Prediction::Report &report, Sport::Problem problem,
          int64_t now, int offset) {
  if (!report.available) {
    const char *reason = problem == Sport::Problem::NotFound ? "Market feed not published yet" :
                         problem == Sport::Problem::BadData ? "Market feed could not be read" :
                         problem == Sport::Problem::NoNetwork ? "No network: markets not loaded" :
                         problem == Sport::Problem::Unavailable ? "Market feed unavailable" :
                         "Market data not loaded yet";
    text(g, reason, LEFT, 126, FreeSansBold18pt7b);
    text(g, "Fetched with the weather, about once an hour.", LEFT, 165, FreeSans12pt7b);
    return;
  }

  // The day's biggest move, at least INVERT_MOVE, is drawn inverted.
  size_t biggest = Prediction::ROWS;
  int most = INVERT_MOVE - 1;
  for (size_t i = 0; i < Prediction::ROWS; ++i) {
    int value;
    if (report.rows[i].venue != Prediction::Venue::None && move(report.rows[i], value) &&
        abs(value) > most) {
      most = abs(value);
      biggest = i;
    }
  }

  // Hot picks first, then the configured topics; the digest lists topics first.
  int y = 60;
  const size_t mine = report.mine;
  const size_t hot = Prediction::ROWS - mine;
  bool previousInverted = false;
  for (size_t n = 0; n < Prediction::ROWS; ++n) {
    const size_t i = n < hot ? mine + n : n - hot;
    const auto &quote = report.rows[i];
    if (quote.venue == Prediction::Venue::None) continue;
    const bool isMine = i < mine;
    const bool inverted = i == biggest;
    if (i == mine || (isMine && i == 0)) {
      header(g, isMine ? "FOR YOU" : "HOT NOW", y);
      y += HEADER_H;
    } else if (!inverted && !previousInverted) {
      g.drawFastHLine(TEXT_X, y - 2, RIGHT - TEXT_X, 0);
    }
    row(g, quote, isMine, inverted, y, report.generated);
    previousInverted = inverted;
    y += ROW_H;
  }

  const bool stale = now > 0 && Sport::stale(now, report.fetchedAt, report.generated,
                                          Schedule::staleAfter(Schedule::Feed::Prediction, report.fetchedAt,
                                                               DeviceProfile::ZONE));
  const bool failed = problem != Sport::Problem::None && problem != Sport::Problem::NotTried;
  text(g, failed ? "Showing last available snapshot" :
                   "% = Yes price (bid-ask midpoint)   c = bid-ask, cents",
       LEFT, 520, FreeSans9pt7b);
  char clock[40];
  Sport::digestClockLabel(report.generated, offset, clock, sizeof(clock));
  char stamp[64];
  snprintf(stamp, sizeof(stamp), "%s %s", stale ? "Stale snapshot:" : "Markets updated", clock);
  text(g, stamp, RIGHT, 520, FreeSansBold9pt7b, true);
}
}  // namespace PredictionView
