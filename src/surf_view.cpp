#include "surf_view.h"

#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace SurfView {
namespace {
using Surf::Icon;
// Layout of the 792 x 528 canvas below the shared header (rule at y 50).
constexpr int16_t W = 792, H = 528, LEFT = 14, RIGHT = 778;
constexpr int16_t TITLE_BASELINE = 81;
constexpr int16_t CHART_L = 150, CHART_R = 778, CHART_T = 104, CHART_B = 222;
constexpr int16_t ROW_TIME = 249, CLOUD_TOP = 268, CLOUD_BOTTOM = 296, CLOUD_LABEL = 317;
constexpr int16_t ROW_PERIOD = 338, ROW_WIND = 369;
constexpr int16_t BAND = 391, SECTION_LABEL = 413, SLOT_W = 100, ICON = 60;
constexpr int16_t SPOTS_X = 5 * SLOT_W + 14;
constexpr int WINDOW = 24;  // Hours on the chart.
constexpr float PI_F = 3.14159265f;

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

// Text where '^' is drawn as a degree ring, which the fonts lack.
void degreeText(Adafruit_GFX &g, const GFXfont *font, int16_t x, int16_t y, const char *value,
                Align align) {
  const char *caret = strchr(value, '^');
  if (!caret) {
    text(g, font, x, y, value, align);
    return;
  }
  char before[Surf::VALUE];
  snprintf(before, sizeof(before), "%.*s", static_cast<int>(caret - value), value);
  const int16_t first = width(g, font, before), ring = 8;
  const int16_t total = first + ring + width(g, font, caret + 1);
  if (align == Align::Center) x -= total / 2;
  else if (align == Align::Right) x -= total;
  text(g, font, x, y, before);
  const int16_t cap = width(g, font, "0") * 13 / 10;  // About the digits' height.
  g.drawCircle(x + first + 4, y - cap + 2, 2, 0);
  text(g, font, x + first + ring, y, caret + 1);
}

// A line `t` pixels thick.
void thick(Adafruit_GFX &g, int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t t,
           uint16_t color = 0) {
  const int16_t dx = x1 - x0, dy = y1 - y0;
  int16_t steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
  if (!steps) steps = 1;
  for (int16_t i = 0; i <= steps; i++) {
    const int16_t x = x0 + dx * i / steps, y = y0 + dy * i / steps;
    if (t <= 2) g.fillRect(x - t / 2, y - t / 2, t, t, color);
    else g.fillCircle(x, y, t / 2, color);
  }
}

void arrow(Adafruit_GFX &g, int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t t,
           int16_t head) {
  const float dx = x1 - x0, dy = y1 - y0, n = sqrtf(dx * dx + dy * dy);
  if (n < 1) return;
  const float ux = dx / n, uy = dy / n;
  thick(g, x0, y0, x1 - ux * head / 2, y1 - uy * head / 2, t);
  const float bx = x1 - ux * head, by = y1 - uy * head, side = head * 0.7f;
  g.fillTriangle(x1, y1, bx + uy * side, by - ux * side, bx - uy * side, by + ux * side, 0);
}

// An arrow pointing where wind from `from` degrees blows to.
void windArrow(Adafruit_GFX &g, int16_t cx, int16_t cy, int16_t from, int16_t r) {
  const float a = (from + 180) * PI_F / 180;
  const float dx = sinf(a) * r, dy = -cosf(a) * r;
  arrow(g, cx - dx, cy - dy, cx + dx, cy + dy, 2, 7);
}

void wave(Adafruit_GFX &g, int16_t x, int16_t y, int16_t w, float amplitude, float length,
          int16_t t) {
  int16_t px = x, py = y;
  for (int16_t i = 2; i <= w; i += 2) {
    const int16_t qx = x + i, qy = y + static_cast<int16_t>(lroundf(amplitude * sinf(i / length)));
    thick(g, px, py, qx, qy, t);
    px = qx;
    py = qy;
  }
}

void cloud(Adafruit_GFX &g, int16_t x, int16_t y) {
  g.fillCircle(x + 12, y + 18, 10, 0);
  g.fillCircle(x + 26, y + 12, 13, 0);
  g.fillCircle(x + 38, y + 19, 9, 0);
  g.fillRoundRect(x + 2, y + 16, 46, 13, 6, 0);
}

void rays(Adafruit_GFX &g, int16_t cx, int16_t cy, int16_t from, int16_t to, int first,
          int last) {
  for (int a = first; a <= last; a += 45) {
    const float r = a * PI_F / 180;
    thick(g, cx + from * cosf(r), cy + from * sinf(r), cx + to * cosf(r), cy + to * sinf(r), 3);
  }
}

void beach(Adafruit_GFX &g, int16_t x, int16_t y) {
  for (int16_t yy : {14, 30, 46}) wave(g, x + 2, y + yy, 24, 3, 4, 2);
  g.fillRect(x + 31, y + 2, 3, 56, 0);
  for (int16_t xx = x + 38; xx < x + ICON; xx += 6)
    for (int16_t yy = y + 6; yy < y + ICON; yy += 8) g.fillRect(xx, yy, 2, 2, 0);
}

// Draws `icon` in the ICON x ICON box at (x, y).
void drawIcon(Adafruit_GFX &g, Icon icon, int16_t x, int16_t y, const Fonts &fonts) {
  const int16_t cx = x + ICON / 2, cy = y + ICON / 2;
  switch (icon) {
    case Icon::SurfaceClean:
      for (int16_t yy : {26, 40, 54}) g.fillRect(x + 4, y + yy - 1, 52, 3, 0);
      thick(g, x + 46, y + 2, x + 46, y + 18, 2);
      thick(g, x + 38, y + 10, x + 54, y + 10, 2);
      thick(g, x + 40, y + 4, x + 52, y + 16, 2);
      thick(g, x + 40, y + 16, x + 52, y + 4, 2);
      break;
    case Icon::SurfaceTextured:
      for (int16_t yy : {18, 34, 50}) wave(g, x + 4, y + yy, 52, 4, 6, 3);
      break;
    case Icon::SurfaceChoppy:
      for (int16_t yy : {20, 38, 56})
        for (int16_t i = 0; i < 6; i++)
          thick(g, x + 4 + i * 9, y + yy + (i % 2 ? -7 : 3), x + 13 + i * 9,
                y + yy + (i % 2 ? 3 : -7), 3);
      g.fillCircle(x + 13, y + 6, 3, 0);
      g.fillCircle(x + 40, y + 6, 3, 0);
      break;
    case Icon::WindOffshore:
    case Icon::WindCross:
    case Icon::WindOnshore: {
      beach(g, x, y);
      int16_t x0 = x + 56, y0 = cy, x1 = x + 8, y1 = cy;  // Offshore: land to sea.
      if (icon == Icon::WindOnshore) { x0 = x + 8; x1 = x + 56; }
      if (icon == Icon::WindCross) { x0 = x1 = x + 32; y0 = y + 6; y1 = y + 56; }
      thick(g, x0, y0, x1, y1, 11, 1);
      arrow(g, x0, y0, x1, y1, 5, 14);
      break;
    }
    case Icon::Water: {
      const int16_t tx = x + 20;
      g.drawRoundRect(tx - 6, y + 2, 13, 40, 6, 0);
      g.drawRoundRect(tx - 5, y + 3, 11, 38, 5, 0);
      g.fillCircle(tx, y + 46, 11, 0);
      g.fillRect(tx - 2, y + 16, 5, 30, 0);
      wave(g, x + 36, y + 30, 22, 3, 3, 3);
      wave(g, x + 36, y + 46, 22, 3, 3, 3);
      break;
    }
    case Icon::TrendUp:
    case Icon::TrendSteady:
    case Icon::TrendDown:
      wave(g, x + 2, y + 44, 34, 4, 5, 3);
      wave(g, x + 2, y + 56, 34, 4, 5, 3);
      if (icon == Icon::TrendUp) arrow(g, x + 48, y + 58, x + 48, y + 4, 5, 14);
      else if (icon == Icon::TrendDown) arrow(g, x + 48, y + 4, x + 48, y + 58, 5, 14);
      else arrow(g, x + 4, y + 22, x + 58, y + 22, 5, 14);
      break;
    case Icon::LightDay:
      g.fillCircle(cx, cy, 13, 0);
      rays(g, cx, cy, 19, 27, 0, 315);
      break;
    case Icon::LightSunset: {
      const int16_t horizon = y + 44;
      g.fillCircle(cx, horizon, 15, 0);
      g.fillRect(x, horizon + 1, ICON, ICON - 45, 1);
      g.fillRect(x + 2, horizon, 56, 3, 0);
      rays(g, cx, horizon, 20, 27, 180, 360);
      g.fillTriangle(cx - 6, horizon + 8, cx + 6, horizon + 8, cx, horizon + 15, 0);
      break;
    }
    case Icon::LightDark: {
      g.fillCircle(cx - 4, cy, 20, 0);
      g.fillCircle(cx + 8, cy - 9, 18, 1);
      static const int16_t stars[][2] = {{48, 10}, {54, 28}};
      for (const auto &star : stars) {
        thick(g, x + star[0] - 4, y + star[1], x + star[0] + 4, y + star[1], 2);
        thick(g, x + star[0], y + star[1] - 4, x + star[0], y + star[1] + 4, 2);
      }
      break;
    }
    case Icon::Storm:
      cloud(g, x + 5, y + 4);
      g.fillTriangle(x + 34, y + 38, x + 22, y + 52, x + 34, y + 50, 0);
      g.fillTriangle(x + 31, y + 48, x + 43, y + 48, x + 27, y + 59, 0);
      break;
    case Icon::Rip:
      wave(g, x + 2, y + 8, 56, 3, 4, 2);
      wave(g, x + 2, y + 20, 56, 3, 4, 2);
      for (int16_t xx = x + 4; xx < x + ICON; xx += 6)
        for (int16_t yy : {46, 54}) g.fillRect(xx, y + yy, 2, 2, 0);
      thick(g, cx, y + 58, cx, y + 10, 11, 1);
      arrow(g, cx, y + 58, cx, y + 8, 5, 14);
      break;
    case Icon::Gust:
      thick(g, x + 4, y + 16, x + 40, y + 16, 3);
      g.drawCircle(x + 44, y + 10, 6, 0);
      g.drawCircle(x + 44, y + 10, 5, 0);
      thick(g, x + 4, y + 30, x + 54, y + 30, 3);
      thick(g, x + 4, y + 44, x + 38, y + 44, 3);
      g.drawCircle(x + 42, y + 50, 6, 0);
      g.drawCircle(x + 42, y + 50, 5, 0);
      break;
    case Icon::Runoff:
      cloud(g, x + 5, y + 2);
      for (int16_t i = 0; i < 4; i++) thick(g, x + 16 + i * 9, y + 34, x + 12 + i * 9, y + 44, 2);
      wave(g, x + 4, y + 54, 52, 3, 4, 3);
      break;
    case Icon::Jelly:
      g.fillCircle(cx, y + 26, 20, 0);
      g.fillRect(x, y + 27, ICON, 22, 1);
      for (int16_t i = 0; i < 4; i++) {
        const int16_t x0 = cx - 14 + i * 9;
        int16_t px = x0, py = y + 30;
        for (int16_t yy = y + 32; yy <= y + 58; yy += 2) {
          const int16_t qx = x0 + static_cast<int16_t>(lroundf(3 * sinf(yy / 4.0f)));
          thick(g, px, py, qx, yy, 2);
          px = qx;
          py = yy;
        }
      }
      break;
    case Icon::Dust:
      g.drawCircle(x + 44, y + 14, 9, 0);
      g.drawCircle(x + 44, y + 14, 8, 0);
      for (int16_t i = 0; i < 20; i++)
        g.fillRect(x + 4 + (i * 37) % 48, y + 20 + (i * 23) % 38, 3, 3, 0);
      break;
    case Icon::Uv:
      rays(g, cx, cy, 20, 27, 0, 315);
      g.fillCircle(cx, cy, 16, 0);
      text(g, fonts.smallBold, cx, cy + 6, "UV", Align::Center, 1);
      break;
    case Icon::Lifeguard:
      g.fillTriangle(x + 12, y + 14, x + 48, y + 14, x + 30, y + 3, 0);
      g.drawRect(x + 18, y + 14, 24, 12, 0);
      g.drawRect(x + 19, y + 15, 22, 10, 0);
      g.fillRect(x + 14, y + 26, 32, 4, 0);
      thick(g, x + 19, y + 30, x + 13, y + 58, 3);
      thick(g, x + 41, y + 30, x + 47, y + 58, 3);
      thick(g, x + 16, y + 44, x + 44, y + 44, 2);
      thick(g, x + 6, y + 56, x + 54, y + 4, 9, 1);
      thick(g, x + 6, y + 56, x + 54, y + 4, 4);
      break;
    case Icon::Clear:
      for (int16_t r = 22; r <= 24; r++) g.drawCircle(cx, cy, r, 0);
      thick(g, x + 18, y + 31, x + 27, y + 40, 4);
      thick(g, x + 27, y + 40, x + 43, y + 21, 4);
      break;
    default:
      break;
  }
}

int16_t chartX(float hours) {
  return CHART_L + static_cast<int16_t>(lroundf((CHART_R - CHART_L) * hours / WINDOW));
}

void drawTitle(Adafruit_GFX &g, const Surf::Report &r, const Fonts &fonts, int64_t now,
               int offset) {
  const char *title = "Next 24 hours";
  text(g, fonts.bold, LEFT, TITLE_BASELINE, title);
  text(g, fonts.small, LEFT + width(g, fonts.bold, title) + 18, TITLE_BASELINE,
       "Offshore wave forecast");
  if (r.fetchedAt <= 0) return;
  char when[8], label[40];
  Sport::clockLabel(r.fetchedAt, offset, when, sizeof(when));
  if (now > 0 && Surf::stale(now, r.fetchedAt)) {
    char date[12];
    Sport::dateLabel(Sport::localDay(r.fetchedAt, offset), date, sizeof(date));
    snprintf(label, sizeof(label), "Old data: %s %s", date, when);
    text(g, fonts.smallBold, RIGHT, TITLE_BASELINE, label, Align::Right);
  } else {
    snprintf(label, sizeof(label), "Updated %s", when);
    text(g, fonts.small, RIGHT, TITLE_BASELINE, label, Align::Right);
  }
}

void drawChart(Adafruit_GFX &g, const Surf::Report &r, const Fonts &fonts, uint8_t first,
               int64_t now) {
  const int count = r.hours - first < WINDOW + 1 ? r.hours - first : WINDOW + 1;
  const int64_t t0 = r.start + static_cast<int64_t>(first) * 3600;
  int highest = 0;
  for (int k = 0; k < count; k++)
    if (r.height[first + k] > highest) highest = r.height[first + k];
  int top = (highest + 49) / 50 * 50;
  if (top < 100) top = 100;
  const int step = top <= 300 ? 50 : 100;
  if (top % step) top += step - top % step;
  auto chartY = [&](int cm) {
    return static_cast<int16_t>(CHART_B - static_cast<int32_t>(CHART_B - CHART_T) * cm / top);
  };
  for (int v = step; v <= top; v += step) {
    const int16_t y = chartY(v);
    for (int16_t x = CHART_L; x < CHART_R; x += 6) g.drawPixel(x, y, 0);
    char label[12];
    snprintf(label, sizeof(label), "%d.%d m", v / 100, v % 100 / 10);
    text(g, fonts.small, CHART_L - 8, y + 5, label, Align::Right);
  }
  g.drawFastHLine(CHART_L, CHART_B, CHART_R - CHART_L, 0);
  for (int k = 0; k + 1 < count; k++) {
    const int16_t a = r.height[first + k], b = r.height[first + k + 1];
    if (a < 0 || b < 0) continue;
    thick(g, chartX(k), chartY(a), chartX(k + 1), chartY(b), 4);
  }
  if (now >= t0 && now < t0 + 3600) {
    const int16_t x = chartX((now - t0) / 3600.0f);
    g.fillTriangle(x - 4, CHART_B + 8, x + 4, CHART_B + 8, x, CHART_B + 2, 0);
  }
}

void drawClouds(Adafruit_GFX &g, const Surf::Report &r, const Fonts &fonts, uint8_t first) {
  text(g, fonts.smallBold, LEFT, CLOUD_TOP + 18, "Cloud cover");
  text(g, fonts.small, LEFT, CLOUD_LABEL, "Daylight only");
  if (!r.sunCount) {
    text(g, fonts.small, CHART_L, CLOUD_TOP + 18, "Daylight times unavailable");
    return;
  }
  const int64_t start = r.start + static_cast<int64_t>(first) * 3600;
  for (int c = 0; c < WINDOW && first + c < r.hours; c++) {
    const int64_t hour = start + c * 3600;
    const int cover = r.cloud[first + c];
    bool daylight = false;
    for (uint8_t i = 0; i < r.sunCount; i++) {
      const int64_t rise = r.suns[2 * i], set = r.suns[2 * i + 1];
      const int64_t from = rise > hour ? rise : hour;
      const int64_t to = set < hour + 3600 ? set : hour + 3600;
      if (from >= to) continue;
      daylight = true;
      const int16_t left = chartX((from - start) / 3600.0f);
      const int16_t right = chartX((to - start) / 3600.0f);
      const int16_t gap = to == hour + 3600 && right - left > 2 ? 2 : 0;
      if (cover >= 0 && right > left) {
        const int16_t height = 2 + (CLOUD_BOTTOM - CLOUD_TOP - 2) * cover / 100;
        g.fillRect(left, CLOUD_BOTTOM - height, right - left - gap, height, 0);
      } else if (cover < 0 && right > left) {
        for (int16_t x = left; x < right - gap; x += 4)
          g.drawPixel(x, (CLOUD_TOP + CLOUD_BOTTOM) / 2, 0);
      }
    }
    if (daylight && c % 3 == 0) {
      char label[6] = "-";
      if (cover >= 0) snprintf(label, sizeof(label), "%d%%", cover);
      text(g, fonts.small, chartX(c), CLOUD_LABEL, label, Align::Center);
    }
  }
}

void drawRows(Adafruit_GFX &g, const Surf::Report &r, const Fonts &fonts, uint8_t first,
              int offset) {
  text(g, fonts.smallBold, LEFT, ROW_TIME + 5, "Israel time");
  text(g, fonts.smallBold, LEFT, ROW_PERIOD + 5, "Swell period");
  text(g, fonts.smallBold, LEFT, ROW_WIND + 5, "Wind km/h");
  for (int c = 0; c < WINDOW / 3; c++) {
    const int k = first + 3 * c;
    if (k >= r.hours) break;
    const int16_t x = chartX(3.0f * c);
    const int64_t local = r.start + static_cast<int64_t>(k) * 3600 + offset * 60;
    char value[12];
    snprintf(value, sizeof(value), "%02d", static_cast<int>(((local / 3600) % 24 + 24) % 24));
    text(g, fonts.smallBold, x, ROW_TIME + 5, value, Align::Center);
    if (r.period[k] >= 0) snprintf(value, sizeof(value), "%d s", r.period[k]);
    else snprintf(value, sizeof(value), "-");
    text(g, fonts.text, x, ROW_PERIOD + 8, value, Align::Center);
    if (r.wind[k] >= 0 && r.direction[k] >= 0) {
      windArrow(g, x - 14, ROW_WIND, r.direction[k], 9);
      snprintf(value, sizeof(value), "%d", r.wind[k]);
      text(g, fonts.text, x + 2, ROW_WIND + 8, value);
    } else {
      text(g, fonts.text, x, ROW_WIND + 8, "-", Align::Center);
    }
  }
}

void drawSlots(Adafruit_GFX &g, const Surf::Report &r, const Fonts &fonts) {
  text(g, fonts.smallBold, LEFT, SECTION_LABEL, "Local conditions");
  for (uint8_t i = 0; i < Surf::SLOTS; i++) {
    const Surf::Slot &s = r.slots[i];
    const int16_t x = i * SLOT_W, cx = x + SLOT_W / 2;
    if (s.alert) g.drawRoundRect(x + 2, 419, SLOT_W - 4, H - 422, 5, 0);
    drawIcon(g, s.icon, cx - ICON / 2, 425, fonts);
    char line[Surf::LABEL + 4];
    fitted(g, fonts.smallBold, s.label, SLOT_W - 6, line, sizeof(line));
    text(g, fonts.smallBold, cx, 501, line, Align::Center);
    fitted(g, fonts.small, s.value, s.alert ? SLOT_W - 8 : SLOT_W - 4, line, sizeof(line));
    degreeText(g, fonts.small, cx, 519, line, Align::Center);
  }
  if (r.more) {
    char more[6];
    snprintf(more, sizeof(more), "+%u", r.more);
    text(g, fonts.smallBold, SPOTS_X - 20, SECTION_LABEL, more, Align::Right);
  }
}

void drawSpots(Adafruit_GFX &g, const Surf::Report &r, const Fonts &fonts) {
  text(g, fonts.smallBold, SPOTS_X, SECTION_LABEL, "World picks now");
  if (!r.spotCount) {
    text(g, fonts.small, SPOTS_X, BAND + 72, "Best spots unavailable");
    return;
  }
  for (uint8_t i = 0; i < r.spotCount; i++) {
    const Surf::Spot &s = r.spots[i];
    const int16_t y = 439 + i * 49;
    char line[Surf::SPOT_NAME + 4];
    fitted(g, fonts.smallBold, s.name, RIGHT - SPOTS_X, line, sizeof(line));
    text(g, fonts.smallBold, SPOTS_X, y, line);
    text(g, fonts.text, SPOTS_X, y + 21, s.value);
    const int16_t room = RIGHT - (SPOTS_X + 12 + width(g, fonts.text, s.value));
    fitted(g, fonts.small, s.note, room, line, sizeof(line));
    text(g, fonts.small, RIGHT, y + 21, line, Align::Right);
  }
}
}  // namespace

void draw(Adafruit_GFX &g, const Surf::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now, int offset) {
  g.setTextWrap(false);
  if (!report.available) {
    const char *headline, *hint;
    Surf::problemText(problem, headline, hint);
    text(g, fonts.heading, W / 2, 240, headline, Align::Center);
    text(g, fonts.text, W / 2, 284, hint, Align::Center);
    return;
  }
  drawTitle(g, report, fonts, now, offset);
  const uint8_t first = now > 0 ? Surf::firstHour(report, now) : 0;
  if (first + 1 < report.hours) {
    drawChart(g, report, fonts, first, now);
    drawRows(g, report, fonts, first, offset);
    drawClouds(g, report, fonts, first);
  } else {
    text(g, fonts.heading, W / 2, 200, "Surf forecast too old", Align::Center);
    text(g, fonts.text, W / 2, 240, "Waiting for the next update.", Align::Center);
  }
  g.drawFastHLine(LEFT, BAND, RIGHT - LEFT, 0);
  drawSlots(g, report, fonts);
  drawSpots(g, report, fonts);
}
}  // namespace SurfView
