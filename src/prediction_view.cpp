// Monochrome market snapshot and price-history chart.
#include "prediction_view.h"
#include "fonts.h"

#include <stdio.h>
#include <string.h>

namespace PredictionView {
namespace {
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

bool fits(Adafruit_GFX &g, const char *s, const GFXfont &font, int room) {
  int16_t left, top;
  uint16_t w, h;
  g.setTextSize(1);
  g.setFont(&font);
  g.getTextBounds(s, 0, 0, &left, &top, &w, &h);
  return left + w <= room;
}

void ellipsis(Adafruit_GFX &g, const char *s, int x, int y, int room,
              const GFXfont &font) {
  char line[Prediction::TITLE + 4];
  size_t n = strlen(s);
  snprintf(line, sizeof(line), "%s", s);
  if (!fits(g, line, font, room)) {
    do {
      memcpy(line + --n, "...", 4);
    } while (n && !fits(g, line, font, room));
  }
  text(g, line, x, y, font);
}

void headline(Adafruit_GFX &g, const char *s) {
  char line[Prediction::TITLE];
  snprintf(line, sizeof(line), "%s", s);
  size_t split = strlen(line);
  while (split && !fits(g, line, FreeSansBold18pt7b, 294)) {
    do { --split; } while (split && s[split] != ' ');
    line[split] = '\0';
  }
  if (!split) {
    ellipsis(g, s, 28, 125, 294, FreeSansBold18pt7b);
    return;
  }
  text(g, line, 28, 125, FreeSansBold18pt7b);
  if (s[split]) ellipsis(g, s + split + 1, 28, 159, 294, FreeSansBold18pt7b);
}

void decimal(unsigned price, char *out, size_t size) {
  if (price % 10)
    snprintf(out, size, "%u.%02u", price / 100, price % 100);
  else if (price % 100)
    snprintf(out, size, "%u.%u", price / 100, price / 10 % 10);
  else
    snprintf(out, size, "%u", price / 100);
}

const char *venue(Prediction::Venue value) {
  return value == Prediction::Venue::Polymarket ? "Polymarket" : "Kalshi";
}

void range(const Prediction::Quote &quote, char *out, size_t size) {
  char bid[8], ask[8];
  decimal(quote.bid, bid, sizeof(bid));
  decimal(quote.ask, ask, sizeof(ask));
  snprintf(out, size, "%s-%s", bid, ask);
}

void chart(Adafruit_GFX &g, const Prediction::Report &report) {
  text(g, "24-hour price history", 357, 89, FreeSansBold12pt7b);
  if (!report.hasHistory) {
    text(g, "Price history unavailable", 357, 174, FreeSans12pt7b);
    return;
  }
  text(g, "Zoomed scale", 764, 89, FreeSans9pt7b, true);
  int low = Prediction::FULL_PRICE, high = 0;
  for (uint16_t point : report.history) {
    if (point == Prediction::MISSING) continue;
    if (point < low) low = point;
    if (point > high) high = point;
  }
  const int span = high - low;
  const int step = span <= 500 ? 200 : span <= 1300 ? 500 : span <= 2700 ? 1000 :
                   span <= 5500 ? 2000 : 4000;
  low = (low / step) * step;
  high = ((high + step - 1) / step) * step;
  if (high - low < 2 * step) {
    if (low >= step) low -= step;
    else high = low + 2 * step;
  }
  if (high > Prediction::FULL_PRICE) high = Prediction::FULL_PRICE;
  constexpr int L = 407, R = 757, T = 116, B = 247;
  auto y = [&](int value) { return T + (high - value) * (B - T) / (high - low); };
  for (int tick = low; tick <= high; tick += step) {
    char label[8];
    snprintf(label, sizeof(label), "%d%%", tick / 100);
    text(g, label, 394, y(tick) + 6, FreeSans9pt7b, true);
    for (int x = L; x < R - 2; x += 7) g.drawFastHLine(x, y(tick), 3, 0);
  }
  int xPrev = -1, yPrev = 0;
  for (size_t i = 0; i < Prediction::POINTS; i++) {
    if (report.history[i] == Prediction::MISSING) {
      xPrev = -1;
      continue;
    }
    const int x = L + (R - L) * i / (Prediction::POINTS - 1);
    const int yy = y(report.history[i]);
    if (xPrev >= 0) {
      g.fillRect(xPrev, yPrev - 1, x - xPrev + 1, 3, 0);
      g.drawFastVLine(x, yy < yPrev ? yy : yPrev, abs(yy - yPrev) + 1, 0);
    }
    g.fillCircle(x, yy, i + 1 == Prediction::POINTS ? 4 : 2, 0);
    xPrev = x;
    yPrev = yy;
  }
  text(g, "24h ago", L, 277, FreeSans9pt7b);
  text(g, "12h ago", 550, 277, FreeSans9pt7b);
  text(g, "Snapshot", R, 277, FreeSans9pt7b, true);
  const auto first = report.history[0], last = report.history[Prediction::POINTS - 1];
  if (first != Prediction::MISSING && last != Prediction::MISSING) {
    const int change = static_cast<int>(last) - first;
    char amount[8], label[32];
    decimal(abs(change), amount, sizeof(amount));
    if (change) snprintf(label, sizeof(label), "%s %s pp in ~24h", change > 0 ? "Up" : "Down", amount);
    else snprintf(label, sizeof(label), "Flat over ~24h");
    text(g, label, 357, 306, FreeSansBold9pt7b);
  }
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
    text(g, reason, 28, 126, FreeSansBold18pt7b);
    text(g, "Fetched with the weather, about once an hour.", 28, 165, FreeSans12pt7b);
    return;
  }

  const auto &hero = report.rows[0];
  g.drawRoundRect(28, 70, 108, 24, 4, 0);
  text(g, venue(hero.venue), 37, 87, FreeSansBold9pt7b);
  headline(g, hero.title);
  char price[12], whole[4], fraction[5], spread[24];
  const unsigned midpoint = (hero.bid + hero.ask + 1u) / 2;
  decimal(midpoint, price, sizeof(price));
  const char *dot = strchr(price, '.');
  snprintf(whole, sizeof(whole), "%u", midpoint / 100);
  text(g, whole, 28, 278, LargeDigitsFont);
  const int x = g.getCursorX();
  if (dot) g.fillRoundRect(x + 2, 269, 10, 10, 1, 0);
  snprintf(fraction, sizeof(fraction), "%s%%", dot ? dot + 1 : "");
  const int suffixX = x + (dot ? 17 : 7);
  const GFXfont &suffixFont = fits(g, fraction, SportDigitsFont, 328 - suffixX)
                                 ? SportDigitsFont : FreeSansBold18pt7b;
  text(g, fraction, suffixX, 278, suffixFont);
  text(g, "Yes midpoint", 28, 305, FreeSansBold12pt7b);
  range(hero, spread, sizeof(spread));
  char bidAsk[32];
  snprintf(bidAsk, sizeof(bidAsk), "%s c bid-ask", spread);
  text(g, bidAsk, 328, 305, FreeSans9pt7b, true);
  g.drawFastVLine(334, 72, 235, 0);
  chart(g, report);

  g.fillRect(28, 326, 737, 2, 0);
  text(g, "Watchlist", 28, 355, FreeSansBold12pt7b);
  text(g, "Venue", 438, 355, FreeSansBold9pt7b);
  text(g, "Midpoint", 637, 355, FreeSansBold9pt7b, true);
  text(g, "Bid-ask (c)", 764, 355, FreeSansBold9pt7b, true);
  g.drawFastHLine(28, 367, 737, 0);
  for (size_t i = 1; i < Prediction::ROWS; ++i) {
    const auto &row = report.rows[i];
    const int y = 394 + (i - 1) * 43;
    if (row.venue != Prediction::Venue::None) {
      ellipsis(g, row.title, 28, y, 394, FreeSans12pt7b);
      text(g, venue(row.venue), 438, y, FreeSans9pt7b);
      decimal((row.bid + row.ask + 1u) / 2, price, sizeof(price));
      strncat(price, "%", sizeof(price) - strlen(price) - 1);
      text(g, price, 637, y, FreeSansBold12pt7b, true);
      range(row, spread, sizeof(spread));
      text(g, spread, 764, y, FreeSans9pt7b, true);
    } else if (i == 1) {
      text(g, "No other eligible quotes", 28, y, FreeSans12pt7b);
    }
    g.drawFastHLine(28, y + 12, 737, 0);
  }
  const bool stale = now > 0 && Sport::stale(now, report.fetchedAt, report.generated);
  const bool failed = problem != Sport::Problem::None && problem != Sport::Problem::NotTried;
  text(g, stale || failed ? "Showing last available snapshot" : "Quotes are snapshots, not live",
       28, 516, FreeSans9pt7b);
  char clock[40];
  Sport::digestClockLabel(report.generated, offset, clock, sizeof(clock));
  char stamp[64];
  snprintf(stamp, sizeof(stamp), "%s %s", stale ? "Stale snapshot:" : "Markets updated", clock);
  text(g, stamp, 764, 516, FreeSansBold9pt7b, true);
}
}  // namespace PredictionView
