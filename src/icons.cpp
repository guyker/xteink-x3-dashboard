// Drawn icons: weather, calendar events, outdoor status, sun events and the
// small tile icons. All draw on the shared canvas.
#include "icons.h"

#include "calendar_events.h"
#include "draw_common.h"
#include "event_icons.h"
#include "outdoor_activity.h"
#include "weather_codes.h"

void drawSun(const IconGrid &g, float cx, float cy, float r) {
  canvas.fillCircle(g.px(cx), g.py(cy), g.len(r), 0);
  const float width = max(2.0f, r * 0.38f * g.s);
  for (uint8_t i = 0; i < 8; i++) {
    const float a = i * PI / 4;
    const float c = cosf(a), s = sinf(a);
    thickLine(g.x + (cx + c * r * 1.5f) * g.s, g.y + (cy + s * r * 1.5f) * g.s,
              g.x + (cx + c * r * 2.05f) * g.s, g.y + (cy + s * r * 2.05f) * g.s,
              width);
  }
}

void drawMoon(const IconGrid &g, float cx, float cy, float r) {
  canvas.fillCircle(g.px(cx), g.py(cy), g.len(r), 0);
  canvas.fillCircle(g.px(cx + r * 0.5f), g.py(cy - r * 0.35f), g.len(r * 0.82f), 1);
}

static void cloudShape(const IconGrid &g, float dy, float grow, uint16_t color) {
  canvas.fillCircle(g.px(8), g.py(13.5f + dy), g.len(4.5f + grow), color);
  canvas.fillCircle(g.px(13.5f), g.py(10.5f + dy), g.len(6 + grow), color);
  canvas.fillCircle(g.px(18.5f), g.py(13.5f + dy), g.len(4.2f + grow), color);
  canvas.fillRoundRect(g.px(3.5f - grow), g.py(13.5f + dy - grow),
                       g.len(18.5f + grow * 2), g.len(5.5f + grow * 2),
                       g.len(2.75f + grow), color);
}

void drawCloud(const IconGrid &g, float dy) {
  cloudShape(g, dy, 1.3f, 1);  // white halo separates the cloud from the sun
  cloudShape(g, dy, 0, 0);
}

void drawWeatherIcon(WeatherCodes::Family family, bool isDay, int16_t x, int16_t y,
                     int16_t size, WeatherCodes::Severity severity,
                     bool freezing, WeatherCodes::Hail hail) {
  using namespace WeatherCodes;
  const IconGrid g = {x, y, size / 24.0f};
  const bool detailed = size >= 36;
  const bool heavy = detailed && severity == Severity::Heavy;
  const auto pellet = [&](float u, float v, float r) {
    canvas.fillCircle(g.px(u), g.py(v), g.len(r), 0);
  };
  const auto crystal = [&](float u, float v) {
    for (float slope : {-0.58f, 0.58f})
      thickLine(g.px(u - 2), g.py(v - 2 * slope), g.px(u + 2), g.py(v + 2 * slope), g.len(0.8f));
    thickLine(g.px(u), g.py(v - 2), g.px(u), g.py(v + 2), g.len(0.8f));
  };
  if (family == Family::Clear) {
    if (isDay) drawSun(g, 12, 12, 5);
    else drawMoon(g, 12, 12, 8);
    return;
  }
  if (family == Family::Fog) {
    cloudShape(g, -4, 0, 0);
    const float bars[][2] = {{3, 21}, {5, 19}, {3, 21}};
    for (uint8_t i = 0; i < (freezing && detailed ? 2 : 3); i++)
      thickLine(g.x + bars[i][0] * g.s, g.y + (17.5f + i * 3) * g.s,
                g.x + bars[i][1] * g.s, g.y + (17.5f + i * 3) * g.s, max(1.5f, 1.5f * g.s));
    if (freezing && detailed) crystal(19, 21);
    return;
  }
  const bool rain = isRain(family), drizzle = family == Family::Drizzle;
  const bool snow = isSnow(family), storm = family == Family::Thunderstorm;
  const bool showers = family == Family::RainShowers || family == Family::SnowShowers;
  const float dy = rain || drizzle || snow || storm ? -4 : 0;
  if (family == Family::MainlyClear) {
    if (isDay) drawSun(g, 9.5f, 9.5f, 4.2f);
    else drawMoon(g, 10, 10, 7);
    drawCloud({static_cast<int16_t>(g.px(9)), static_cast<int16_t>(g.py(10.5f)),
               g.s * 0.6f}, 0);
    return;
  }
  if (family == Family::PartlyCloudy) {
    if (isDay) drawSun(g, 8, 7.5f, 3.4f);
    else drawMoon(g, 8, 7, 5);
  }
  drawCloud(g, family == Family::PartlyCloudy ? 2 : dy);
  if (rain || drizzle) {
    if (freezing && detailed) crystal(20.5f, 20.5f);
    const int count = freezing && detailed ? 2 : heavy ? 4 : 3;
    for (int i = 0; i < count; ++i) {
      const float u = 6.5f + 4 * i, v = showers && i % 2 ? 19 : 17;
      if (drizzle) pellet(u, v + 3, heavy ? 1.3f : 0.9f);
      else thickLine(g.px(u + 2), g.py(v), g.px(u), g.py(v + 4),
                     g.len(heavy ? 2 : 1.4f));
    }
  } else if (snow) {
    for (int i = 0; i < (heavy ? 4 : 3); ++i) {
      const float u = 6 + 4.5f * i, v = showers && i % 2 ? 21 : 18;
      if (family == Family::SnowGrains || !detailed) pellet(u, v, 1.2f);
      else crystal(u, v);
    }
  } else if (storm) {
    canvas.fillTriangle(g.px(14), g.py(16), g.px(9.5f), g.py(21), g.px(13), g.py(21), 0);
    canvas.fillTriangle(g.px(11.5f), g.py(19.5f), g.px(15.5f), g.py(19.5f),
                        g.px(10.5f), g.py(23), 0);
    if (heavy) {
      canvas.fillTriangle(g.px(6), g.py(16), g.px(3), g.py(20), g.px(6), g.py(19), 0);
      canvas.fillTriangle(g.px(5), g.py(19), g.px(8), g.py(19), g.px(4), g.py(23), 0);
    }
    if (detailed && hail != Hail::None) {
      pellet(18, 19, hail == Hail::Heavy ? 1.5f : 1.0f);
      pellet(21, 22, hail == Hail::Heavy ? 1.5f : 1.0f);
    }
  }
}

void drawWeatherIcon(int code, bool isDay, int16_t x, int16_t y, int16_t size) {
  if (const auto *condition = WeatherCodes::lookup(code))
    drawWeatherIcon(condition->family, isDay, x, y, size, condition->severity,
                    condition->freezing, condition->hail);
}

// A star of David outline: two interlaced triangles drawn twice for weight.
void drawStarOfDavid(Adafruit_GFX &g, int16_t cx, int16_t cy, int16_t r, uint16_t ink) {
  for (int16_t t = 0; t < 2; t++) {
    const float s = r - t;
    g.drawTriangle(cx, cy - s, cx - s * 0.866f, cy + s / 2, cx + s * 0.866f, cy + s / 2, ink);
    g.drawTriangle(cx, cy + s, cx - s * 0.866f, cy - s / 2, cx + s * 0.866f, cy - s / 2, ink);
  }
}

// Calendar event icon in a square of EVENT_ICON_SIZE pixels at (x, y) on `g`. The flags
// and the matzah have no suitable monochrome emoji and are drawn here.
void drawEventIcon(Adafruit_GFX &g, Calendar::Icon icon, int16_t x, int16_t y,
                   uint16_t ink) {
  const uint16_t paper = !ink;
  constexpr int16_t s = EVENT_ICON_SIZE;
  const uint8_t index = static_cast<uint8_t>(icon);
  if (index < sizeof(EVENT_ICONS) / sizeof(EVENT_ICONS[0]) && EVENT_ICONS[index]) {
    g.drawBitmap(x, y, EVENT_ICONS[index], s, s, ink);
    return;
  }
  if (icon == Calendar::Icon::Matzah) {
    // A square cracker: outline, rows of perforations and a few baked spots.
    const int16_t m = 3, side = s - 2 * m;
    for (int16_t t = 0; t < 3; t++)
      g.drawRoundRect(x + m + t, y + m + t, side - 2 * t, side - 2 * t, 6 - t, ink);
    for (int16_t row = y + m + 10; row < y + m + side - 6; row += 9)
      for (int16_t px = x + m + 7; px < x + m + side - 7; px += 5) g.fillRect(px, row, 3, 3, ink);
    const int8_t spots[][3] = {{15, 15, 4}, {40, 21, 3}, {26, 35, 4}, {44, 45, 4}, {13, 46, 3}};
    for (const auto &spot : spots) g.fillCircle(x + spot[0], y + spot[1], spot[2], ink);
    return;
  }
  const int16_t h = s * 7 / 10, top = y + (s - h) / 2;
  if (icon == Calendar::Icon::IsraelFlag) {
    g.drawRoundRect(x, top, s, h, 3, ink);
    g.drawRoundRect(x + 1, top + 1, s - 2, h - 2, 2, ink);
    const int16_t stripe = h / 7;
    g.fillRect(x + 1, top + stripe, s - 2, stripe, ink);
    g.fillRect(x + 1, top + h - 2 * stripe, s - 2, stripe, ink);
    drawStarOfDavid(g, x + s / 2, top + h / 2, h / 5, ink);
  } else if (icon == Calendar::Icon::UsFlag) {
    const int16_t stripe = h / 13;
    const int16_t height = stripe * 13;
    for (int16_t i = 0; i < 13; i += 2) g.fillRect(x, top + i * stripe, s, stripe, ink);
    g.drawRect(x, top, s, height, ink);
    const int16_t cantonW = s * 2 / 5, cantonH = stripe * 7;
    g.fillRect(x, top, cantonW, cantonH, ink);
    for (int16_t row = 0; row < 4; row++)
      for (int16_t col = 0; col < 5; col++)
        g.fillRect(x + 3 + col * (cantonW - 6) / 4 - 1 + (row % 2) * 2,
                   top + 3 + row * (cantonH - 6) / 3 - 1, 2, 2, paper);
  }
}

// An event icon reduced to `size` pixels: drawn full size off-screen, then each
// target pixel is inked when at least a third of its source area is. An icon
// on a filled tile (its outer ring mostly ink) is inverted inside a thin frame
// so it does not read as a dark block at this size.
void drawSmallEventIcon(Calendar::Icon icon, int16_t x, int16_t y, int16_t size) {
  constexpr int16_t s = EVENT_ICON_SIZE, ring = 4;
  static GFXcanvas1 full(s, s);
  if (!full.getBuffer() || size <= 0 || size > s) return;
  full.fillScreen(0);
  drawEventIcon(full, icon, 0, 0, 1);
  int32_t edge = 0, edgeArea = 0;
  for (int16_t sy = 0; sy < s; sy++)
    for (int16_t sx = 0; sx < s; sx++)
      if (sx < ring || sy < ring || sx >= s - ring || sy >= s - ring) {
        edge += full.getPixel(sx, sy);
        edgeArea++;
      }
  const bool invert = 2 * edge > edgeArea;
  for (int16_t ty = 0; ty < size; ty++) {
    const int16_t y0 = ty * s / size, y1 = (ty + 1) * s / size;
    for (int16_t tx = 0; tx < size; tx++) {
      const int16_t x0 = tx * s / size, x1 = (tx + 1) * s / size;
      int16_t inked = 0;
      for (int16_t sy = y0; sy < y1; sy++)
        for (int16_t sx = x0; sx < x1; sx++) inked += full.getPixel(sx, sy);
      const int16_t area = (x1 - x0) * (y1 - y0);
      if (invert ? 3 * (area - inked) >= area : 3 * inked >= area)
        canvas.drawPixel(x + tx, y + ty, 0);
    }
  }
  if (invert) canvas.drawRoundRect(x, y, size, size, 3, 0);
}

void drawTrendTriangle(int16_t x, int16_t mid, bool rising) {
  if (rising) canvas.fillTriangle(x, mid + 5, x + 12, mid + 5, x + 6, mid - 6, 0);
  else canvas.fillTriangle(x, mid - 5, x + 12, mid - 5, x + 6, mid + 6, 0);
}

const char *solarEventText(SolarEvent event) {
  if (event == SolarEvent::Dawn) return "Dawn";
  return event == SolarEvent::Sunrise ? "Sunrise" : "Sunset";
}

void drawSolarEvent(SolarEvent event, int16_t x, int16_t y) {
  canvas.fillCircle(x + 10, y + 8, 5, 0);
  canvas.fillRect(x + 4, y + 8, 13, 6, 1);
  canvas.fillRect(x + 1, y + 8, 19, 2, 0);
  if (event == SolarEvent::Dawn) {
    canvas.drawFastVLine(x + 10, y, 2, 0);
    canvas.drawLine(x + 2, y + 3, x + 4, y + 5, 0);
    canvas.drawLine(x + 18, y + 3, x + 16, y + 5, 0);
  } else {
    const int16_t tip = y + (event == SolarEvent::Sunrise ? 12 : 19);
    const int16_t wing = tip + (event == SolarEvent::Sunrise ? 4 : -4);
    canvas.drawFastVLine(x + 10, y + 12, 8, 0);
    canvas.drawLine(x + 6, wing, x + 10, tip, 0);
    canvas.drawLine(x + 14, wing, x + 10, tip, 0);
  }
}

void drawOutdoorIcon(OutdoorActivity::Status status, int16_t x, int16_t y,
                     float scale) {
  using OutdoorActivity::Status;
  const IconGrid g = {x, y, scale};
  auto line = [&](int x0, int y0, int x1, int y1) {
    thickLine(g.px(x0), g.py(y0), g.px(x1), g.py(y1), g.len(4));
  };
  auto triangle = [&](int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color = 0) {
    canvas.fillTriangle(g.px(x0), g.py(y0), g.px(x1), g.py(y1), g.px(x2), g.py(y2), color);
  };
  auto rect = [&](int x0, int y0, int w, int h, uint16_t color = 0) {
    canvas.fillRect(g.px(x0), g.py(y0), g.len(w), g.len(h), color);
  };
  switch (status) {
    case Status::Go: {
      canvas.fillCircle(g.px(16), g.py(8), g.len(4), 0);
      line(15, 16, 12, 26);
      line(15, 16, 8, 20);
      line(8, 20, 5, 25);
      line(15, 16, 21, 22);
      line(21, 22, 26, 22);
      line(12, 26, 20, 32);
      line(20, 32, 23, 39);
      line(12, 26, 10, 33);
      line(10, 33, 4, 39);
      triangle(34, 10, 26, 30, 42, 30);
      line(34, 29, 34, 38);
      break;
    }
    case Status::Unavailable:
      for (int r = g.len(18); r <= g.len(20); r++)
        canvas.drawCircle(g.px(22), g.py(22), r, 0);
      line(15, 22, 29, 22);
      break;
    case Status::Layer:
      rect(12, 9, 20, 30);
      triangle(12, 9, 2, 26, 12, 31);
      triangle(32, 9, 42, 26, 32, 31);
      triangle(17, 9, 27, 9, 22, 16, 1);
      rect(21, 16, 2, 22, 1);
      break;
    case Status::Rain:
      canvas.fillCircle(g.px(22), g.py(21), g.len(19), 0);
      rect(3, 22, 39, 19, 1);
      line(22, 18, 22, 34);
      line(22, 34, 26, 39);
      line(26, 39, 32, 37);
      break;
    case Status::Wind:
      line(4, 13, 28, 13);
      line(28, 13, 33, 9);
      line(33, 9, 30, 5);
      line(7, 23, 34, 23);
      line(34, 23, 40, 18);
      line(4, 32, 25, 32);
      line(25, 32, 29, 36);
      line(29, 36, 25, 40);
      break;
    case Status::Heat:
      for (int i = 0; i < g.len(1); i++)
        canvas.drawRoundRect(g.px(16) + i, g.py(3) + i, g.len(13) - 2 * i,
                             g.len(32) - 2 * i, g.len(6) - i, 0);
      canvas.fillCircle(g.px(22), g.py(33), g.len(9), 0);
      line(22, 12, 22, 32);
      line(33, 12, 38, 12);
      line(33, 19, 38, 19);
      break;
    case Status::Storm:
      triangle(25, 2, 9, 25, 26, 25);
      triangle(18, 19, 35, 19, 16, 42);
      break;
  }
}

const char *temperatureTagText(OutdoorActivity::TemperatureTag tag) {
  using OutdoorActivity::TemperatureTag;
  switch (tag) {
    case TemperatureTag::Freezing: return "Freezing";
    case TemperatureTag::Cold: return "Cold";
    case TemperatureTag::Chilly: return "Chilly";
    case TemperatureTag::Warm: return "Warm";
    case TemperatureTag::Hot: return "Hot";
    case TemperatureTag::ExtremeHeat: return "Extreme heat";
    case TemperatureTag::None: return nullptr;
  }
  return nullptr;
}

// Icons for the next-hour figures, designed on an 18 px grid and scaled to `size`:
// 0 rain drop, 1 thermometer, 2 wind.
void drawMiniIcon(int kind, int16_t x, int16_t y, int16_t size) {
  const float f = size / 18.0f;
  auto px = [&](float v) { return static_cast<int16_t>(lroundf(v * f)); };
  const float stroke = fmaxf(2, 2 * f);
  switch (kind) {
    case 0:
      canvas.fillTriangle(x + px(9), y, x + px(3), y + px(10), x + px(15), y + px(10), 0);
      canvas.fillCircle(x + px(9), y + px(11), px(6), 0);
      canvas.fillCircle(x + px(7), y + px(12), px(2), 1);
      break;
    case 1:
      canvas.drawRoundRect(x + px(5), y, px(9), px(13), px(4), 0);
      canvas.drawRoundRect(x + px(5) + 1, y + 1, px(9) - 2, px(13) - 2, px(4) - 1, 0);
      canvas.fillCircle(x + px(9), y + px(13), px(5), 0);
      thickLine(x + px(9), y + px(4), x + px(9), y + px(12), stroke * 0.75f);
      break;
    default:
      thickLine(x + px(1), y + px(5), x + px(13), y + px(5), stroke);
      thickLine(x + px(13), y + px(5), x + px(15), y + px(2), stroke);
      thickLine(x + px(1), y + px(10), x + px(16), y + px(10), stroke);
      thickLine(x + px(1), y + px(15), x + px(11), y + px(15), stroke);
      thickLine(x + px(11), y + px(15), x + px(13), y + px(18), stroke);
      break;
  }
}
