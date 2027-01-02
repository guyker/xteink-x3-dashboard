// Hebrew front-page index and the optional side-by-side advertisement.
#include "then_here_view.h"
#include "draw_common.h"
#include "fonts.h"

namespace ThenHereView {
static int width(const char *visual) {
  int16_t x, y;
  uint16_t w, h;
  canvas.getTextBounds(visual, 0, 0, &x, &y, &w, &h);
  return w + x;
}

static void right(int x, int y, const char *visual) {
  canvas.setCursor(x - width(visual), y);
  canvas.print(visual);
}

static bool visualLine(const char *text, char (&out)[65]) {
  if (Hebrew::toVisual(text, out, sizeof(out))) return true;
  // A wrapped line can contain only a number or punctuation.
  const size_t size = strlen(text);
  if (size >= sizeof(out) || strspn(text, " 0123456789():-'.,") != size) return false;
  memcpy(out, text, size + 1);
  return true;
}

static int lines(const char *text, const GFXfont &font, int x, int y, int span, int step,
                 int bottom = 475) {
  canvas.setFont(&font);
  while (*text && y <= bottom) {
    char visual[65] = {}, best[65] = {};
    const char *end = text;
    for (const char *at = text; ; ++at) {
      if (*at != ' ' && *at) continue;
      char logical[ThenHere::HEADLINE];
      const size_t bytes = at - text;
      if (bytes >= sizeof(logical)) break;
      memcpy(logical, text, bytes);
      logical[bytes] = 0;
      if (visualLine(logical, visual)) {
        if (width(visual) > span) break;
        strcpy(best, visual);
        end = at;
      }
      if (!*at) break;
    }
    if (end == text) break;
    right(x, y, best);
    y += step;
    while (*end == ' ') ++end;
    text = end;
  }
  return y;
}

void draw(const ThenHere::Report &r, const uint8_t *ad, int64_t now) {
  constexpr int RIGHT = 756;
  canvas.setTextColor(0);
  if (!r.edition) {
    lines("אז וכאן", HebrewHeadlineFont, RIGHT, 110, 700, 51);
    lines(!r.from || (now && !ThenHere::current(r, now))
              ? "ממתינים לגיליון מהארכיון" : "אין גיליון בלוח ליום זה",
          HebrewSansFont, RIGHT, 165, 700, 34);
    return;
  }
  lines("אז וכאן", HebrewSansFont, 170, 80, 134, 28);
  lines(r.paper, HebrewHeadlineFont, RIGHT, 117, 620, 50);
  canvas.setFont(&HebrewSansFont);
  char date[16];
  snprintf(date, sizeof(date), "%02lu.%02lu.%04lu", static_cast<unsigned long>(r.edition % 100),
           static_cast<unsigned long>(r.edition / 100 % 100),
           static_cast<unsigned long>(r.edition / 10000));
  canvas.setCursor(36, 111);
  canvas.print(date);
  canvas.drawFastHLine(36, 132, 720, 0);
  canvas.drawFastHLine(36, 135, 720, 0);
  const bool showAd = ad != nullptr;
  if (showAd) {
    canvas.drawRect(35, 152, ThenHere::AD_WIDTH + 2, ThenHere::AD_HEIGHT + 2, 0);
    canvas.drawBitmap(36, 153, ad, ThenHere::AD_WIDTH, ThenHere::AD_HEIGHT, 0);
    canvas.drawFastVLine(332, 152, 321, 0);
  }
  const int span = showAd ? 400 : 720;
  int y = lines(r.headline, HebrewHeadlineFont, RIGHT, 185, span, 48);
  if (r.subhead[0]) y = lines(r.subhead, HebrewSansFont, RIGHT, y - 3, span, 30) + 5;
  if (r.summary[0])
    y = lines(r.summary, HebrewSansFont, RIGHT, y + 1, span, 27) + 6;
  if (!showAd && r.more[0][0] && y <= 420) {
    canvas.drawFastHLine(36, y - 12, 720, 0);
    y += 18;
    for (const auto &headline : r.more) {
      if (!headline[0] || y > 440) break;
      y = lines(headline, HebrewSansFont, RIGHT, y, 715, 27) + 8;
    }
  }
  canvas.drawFastHLine(36, 484, 720, 0);
  lines("עמוד 1", HebrewSansFont, RIGHT, 513, 350, 28, 513);
  lines("נוסח מקוצר", HebrewSansFont, 520, 513, 200, 28, 513);
  if (!ThenHere::current(r, now))
    lines("גיליון שמור", HebrewSansFont, 280, 513, 244, 28, 513);
  else if (r.fallback)
    lines("מגיליון קודם", HebrewSansFont, 280, 513, 244, 28, 513);
}
}
