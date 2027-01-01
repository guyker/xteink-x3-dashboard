// The top bar shared by every dashboard: title, date or Hebrew calendar text,
// weekend glyph, fetch status, battery and moon.
#include "weather_screens.h"

#include "battery.h"
#include "calendar_events.h"
#include "data_parse.h"
#include "fonts.h"
#include "moon.h"
#include "schedule.h"
#include "timeline.h"
#include "weekend.h"

enum class WeekendGlyph : uint8_t {
  None, Dawn, Sunset, Sun, Candles, Cup, Stars, Book, Challah, Havdalah, Coffee, Lamp, Twilight
};

static constexpr int16_t WEEKEND_GLYPH = 26;

static WeekendGlyph weekendGlyph(Weekend::Phase phase) {
  using G = WeekendGlyph;
  // Rows: Friday day, Friday evening, Shabbat, Saturday night.
  static const G sets[][4] = {
      {G::Dawn, G::Candles, G::Cup, G::Stars},        // 1 Shabbat rhythm
      {G::Book, G::Candles, G::Challah, G::Havdalah}, // 2 Table and tradition
      {G::Dawn, G::Sunset, G::Sun, G::Stars},         // 3 Sky clock
      {G::Coffee, G::Lamp, G::Book, G::Twilight},     // 4 Slow weekend
  };
  constexpr int set = X3_WEEKEND_ICON_SET;
  static_assert(set >= 0 && set <= 4, "X3_WEEKEND_ICON_SET must be 0-4");
  if (set == 0 || phase == Weekend::Phase::None) return G::None;
  return sets[set > 0 ? set - 1 : 0][static_cast<uint8_t>(phase) - 1];
}

static void drawSparkle(int16_t x, int16_t y, int16_t r) {
  canvas.fillTriangle(x, y - r, x - 2, y, x + 2, y, 0);
  canvas.fillTriangle(x, y + r, x - 2, y, x + 2, y, 0);
  canvas.fillTriangle(x - r, y, x, y - 2, x, y + 2, 0);
  canvas.fillTriangle(x + r, y, x, y - 2, x, y + 2, 0);
}

static void drawFlame(int16_t x, int16_t base, int16_t height) {
  canvas.fillCircle(x, base - 2, 2, 0);
  canvas.fillTriangle(x - 2, base - 2, x + 2, base - 2, x, base - height, 0);
}

// A horizon with the upper half of the sun; rays above, or an arrow below for sunset.
static void drawHorizonSun(int16_t cx, int16_t cy, bool setting) {
  const int16_t horizon = cy + 5;
  canvas.fillCircle(cx, horizon, 7, 0);
  canvas.fillRect(cx - 8, horizon + 1, 17, 8, 1);
  canvas.fillRect(cx - 12, horizon + 1, 25, 2, 0);
  for (int i = 0; i < 5; i++) {
    const float a = PI * (1.0f + i / 4.0f);
    thickLine(cx + cosf(a) * 10, horizon + sinf(a) * 10, cx + cosf(a) * 13,
              horizon + sinf(a) * 13, 2);
  }
  if (setting) canvas.fillTriangle(cx - 4, horizon + 6, cx + 4, horizon + 6, cx, horizon + 10, 0);
}

static void drawOpenBook(int16_t cx, int16_t cy) {
  for (int16_t side : {-1, 1}) {
    const int16_t outer = cx + side * 12;
    thickLine(cx, cy - 6, outer, cy - 8, 2);
    thickLine(outer, cy - 8, outer, cy + 7, 2);
    thickLine(outer, cy + 7, cx, cy + 9, 2);
    for (int16_t row = 0; row < 3; row++)
      canvas.drawLine(cx + side * 3, cy - 3 + row * 4, cx + side * 9, cy - 4 + row * 4, 0);
  }
  thickLine(cx, cy - 6, cx, cy + 9, 2);
}

static void drawWeekendGlyph(WeekendGlyph glyph, int16_t cx, int16_t cy) {
  using G = WeekendGlyph;
  switch (glyph) {
    case G::Dawn: drawHorizonSun(cx, cy, false); break;
    case G::Sunset: drawHorizonSun(cx, cy, true); break;
    case G::Sun:
      canvas.fillCircle(cx, cy, 6, 0);
      for (int i = 0; i < 8; i++) {
        const float a = PI * i / 4;
        thickLine(cx + cosf(a) * 9, cy + sinf(a) * 9, cx + cosf(a) * 12, cy + sinf(a) * 12, 2);
      }
      break;
    case G::Candles:
      for (int16_t x : {static_cast<int16_t>(cx - 5), static_cast<int16_t>(cx + 5)}) {
        canvas.fillRect(x - 3, cy - 2, 6, 13, 0);
        drawFlame(x, cy - 4, 9);
      }
      canvas.fillRect(cx - 11, cy + 11, 22, 2, 0);
      break;
    case G::Cup:
      canvas.fillTriangle(cx - 9, cy - 11, cx + 9, cy - 11, cx, cy + 1, 0);
      canvas.fillRect(cx - 9, cy - 11, 19, 3, 0);
      canvas.fillRect(cx - 1, cy, 3, 9, 0);
      canvas.fillRoundRect(cx - 7, cy + 9, 15, 3, 1, 0);
      canvas.drawLine(cx - 6, cy - 7, cx + 6, cy - 7, 1);
      break;
    case G::Stars:
      drawSparkle(cx - 4, cy + 1, 9);
      drawSparkle(cx + 8, cy - 8, 5);
      drawSparkle(cx + 8, cy + 9, 4);
      break;
    case G::Book: drawOpenBook(cx, cy); break;
    case G::Challah:
      canvas.fillRoundRect(cx - 13, cy - 5, 27, 13, 6, 0);
      canvas.fillCircle(cx, cy - 6, 5, 0);
      for (int16_t x = -7; x <= 7; x += 7) thickLine(cx + x - 2, cy - 4, cx + x + 3, cy + 7, 2, 1);
      canvas.fillRect(cx - 13, cy + 10, 27, 2, 0);
      break;
    case G::Havdalah:
      canvas.fillRect(cx - 4, cy - 3, 8, 15, 0);
      for (int16_t y = cy - 1; y < cy + 12; y += 4) canvas.drawLine(cx - 4, y + 3, cx + 3, y, 1);
      drawFlame(cx, cy - 5, 9);
      drawSparkle(cx + 9, cy - 9, 4);
      drawSparkle(cx - 9, cy - 4, 3);
      break;
    case G::Coffee:
      canvas.fillRoundRect(cx - 10, cy - 3, 15, 13, 3, 0);
      canvas.drawCircle(cx + 6, cy + 2, 4, 0);
      canvas.drawCircle(cx + 6, cy + 2, 3, 0);
      canvas.fillRect(cx - 12, cy + 11, 21, 2, 0);
      for (int16_t x : {static_cast<int16_t>(cx - 6), static_cast<int16_t>(cx)}) {
        thickLine(x, cy - 6, x + 2, cy - 9, 1.5f);
        thickLine(x + 2, cy - 9, x, cy - 12, 1.5f);
      }
      break;
    case G::Lamp:
      canvas.fillTriangle(cx - 10, cy - 1, cx + 10, cy - 1, cx - 5, cy - 11, 0);
      canvas.fillTriangle(cx + 10, cy - 1, cx - 5, cy - 11, cx + 5, cy - 11, 0);
      canvas.fillRect(cx - 1, cy - 1, 3, 11, 0);
      canvas.fillRoundRect(cx - 7, cy + 10, 15, 3, 1, 0);
      drawSparkle(cx + 11, cy - 11, 3);
      break;
    case G::Twilight:
      canvas.fillCircle(cx, cy, 11, 0);
      canvas.fillCircle(cx, cy, 8, 1);
      canvas.fillRect(cx, cy - 8, 9, 17, 0);
      canvas.fillCircle(cx, cy, 8, 0);
      canvas.fillRect(cx - 8, cy - 8, 8, 17, 1);
      break;
    case G::None: break;
  }
}

// The weekend part of the day at the observation time, using that day's sunset,
// else the nearest forecast day's, else a typical sunset for the month.
static Weekend::Phase weekendPhase(const WeatherReport &weather) {
  const int64_t now = DataParse::minuteOf(weather.observedAt.substring(0, 16).c_str());
  if (now < 0) return Weekend::Phase::None;
  const int minute = now % Timeline::MINUTES_PER_DAY;
  const Timeline::SunDay *sun = Timeline::sunDayAt(weather.sun, FORECAST_DAYS, now);
  for (uint8_t i = 0; !sun && i < FORECAST_DAYS; i++)
    if (weather.sun[i].available()) sun = &weather.sun[i];
  const int sunset = sun ? sun->set % Timeline::MINUTES_PER_DAY :
      Weekend::typicalSunset(weather.observedAt.substring(5, 7).toInt());
  return Weekend::phase(DataParse::weekday(weather.observedAt.c_str()), minute, sunset);
}

// Today's calendar events (or the Hebrew date if none), centred between the title
// and the date with the moon phase disc just before them. Up to two events
// are shown, separated by a dot; if they do not fit, only the first, then its
// English title in a smaller font, then none. On Friday and Saturday a weekend
// glyph precedes the text, and a built-in notable date follows it, each only if
// it still fits (the glyph is kept before the note). Without room for the moon,
// nothing is drawn.
static void drawHeaderStatus(const WeatherReport &weather, const Calendar::Events *events,
                             int16_t left, int16_t right) {
  constexpr int16_t radius = 13, mid = 28, margin = 24, dotGap = 14;
  constexpr int16_t glyphGap = 10, dotWidth = 2 * dotGap + 4, moonGap = 14;
  if (!weather.available || right - left < 2 * margin + 2 * radius) return;
  const int64_t local = DataParse::minuteOf(weather.observedAt.substring(0, 16).c_str());
  const Moon::Phase phase = local >= 0 ? Moon::at(utcCivilMinute(local)) :
                                         Moon::Phase{};
  const int16_t areaLeft = left + margin, area = right - margin - areaLeft;
  const int16_t moonWidth = phase.valid ? 2 * radius + moonGap : 0;
  Calendar::Event today[2];
  char date[Calendar::DATE];
  weather.observedAt.substring(0, 10).toCharArray(date, sizeof(date));
  const uint8_t count = events ? Calendar::eventsOn(*events, date, today, 2) : 0;
  const int16_t room = area - moonWidth;
  String texts[2];
  const GFXfont *fonts[2];
  int16_t widths[2];
  uint8_t shown = 0;
  int16_t width = 0;
  if (!count) {
    const char *hebrewDate = events ? Calendar::hebrewDateOn(*events, date) : nullptr;
    if (hebrewDate && textWidth(hebrewDate, &HebrewSansFont) <= room) {
      texts[0] = hebrewDate;
      fonts[0] = &HebrewSansFont;
      shown = 1;
      width = textWidth(texts[0], fonts[0]);
    }
  } else {
    for (uint8_t i = 0; i < count; i++) {
      eventText(today[i], texts[i], fonts[i]);
      widths[i] = textWidth(texts[i], fonts[i]);
    }
    if (count == 2 && widths[0] + dotWidth + widths[1] <= room) {
      shown = 2;
      width = widths[0] + dotWidth + widths[1];
    } else if (widths[0] <= room) {
      shown = 1;
      width = widths[0];
    } else if (textWidth(today[0].title, &FreeSans9pt7b) <= room) {
      texts[0] = today[0].title;
      fonts[0] = &FreeSans9pt7b;
      shown = 1;
      width = textWidth(texts[0], fonts[0]);
    }
  }
  const WeekendGlyph glyph = DeviceProfile::CALENDAR ? weekendGlyph(weekendPhase(weather)) :
                                                       WeekendGlyph::None;
  const int16_t glyphWidth = WEEKEND_GLYPH + (shown ? glyphGap : 0);
  const bool withGlyph = glyph != WeekendGlyph::None && width + glyphWidth <= room;
  if (withGlyph) width += glyphWidth;
  const char *note = DeviceProfile::CALENDAR ? Calendar::notableDate(date) : nullptr;
  const GFXfont *noteFont = nullptr;
  int16_t noteWidth = 0;
  if (note) {
    const int16_t separator = shown ? dotWidth : withGlyph ? glyphGap : 0;
    for (const GFXfont *font : {&FreeSans12pt7b, &FreeSans9pt7b}) {
      noteWidth = separator + textWidth(note, font);
      if (width + noteWidth <= room) {
        noteFont = font;
        break;
      }
    }
    if (noteFont) width += noteWidth;
  }
  // The moon and the text are centred together; the gap only separates the two.
  const int16_t total = (phase.valid ? 2 * radius : 0) + (phase.valid && width ? moonGap : 0) + width;
  if (!total) return;
  int16_t x = areaLeft + (area - total) / 2;
  if (phase.valid) {
    drawMoonDisc(x + radius, mid, radius, phase);
    x += 2 * radius + moonGap;
  }
  if (!width) return;
  if (withGlyph) {
    drawWeekendGlyph(glyph, x + WEEKEND_GLYPH / 2, mid);
    x += WEEKEND_GLYPH + glyphGap;
  }
  if (shown) {
    x = drawText(texts[0], x, 36, fonts[0]);
    if (shown == 2) {
      canvas.fillCircle(x + dotGap + 2, mid + 2, 2, 0);
      x = drawText(texts[1], x + dotWidth, 36, fonts[1]);
    }
  }
  if (noteFont) {
    if (shown) {
      canvas.fillCircle(x + dotGap + 2, mid + 2, 2, 0);
      x += dotWidth;
    }
    drawText(note, x, 36, noteFont);
  }
}

// Battery charge as a battery outline on the header rule, under the date and
// time. Low: it grows and states the charge left. Critical: it turns black and
// asks for a charge.
static int16_t drawBatteryShell(int16_t left, int16_t top, int16_t right, int16_t height,
                                bool solid) {
  const int16_t nubWidth = height > 10 ? 4 : 3, nubHeight = height > 10 ? 9 : 6;
  const int16_t bodyRight = right - nubWidth;
  canvas.fillRect(left - 6, top, right - left + 6, height, 1);
  const int16_t radius = height > 10 ? 4 : 2;
  if (solid) canvas.fillRoundRect(left, top, bodyRight - left, height, radius, 0);
  else canvas.drawRoundRect(left, top, bodyRight - left, height, radius, 0);
  if (!solid && height > 10)
    canvas.drawRoundRect(left + 1, top + 1, bodyRight - left - 2, height - 2, radius - 1, 0);
  canvas.fillRect(bodyRight, top + (height - nubHeight) / 2, nubWidth, nubHeight, 0);
  return bodyRight;
}

static void drawBatteryGauge(const Battery::Reading &battery, int16_t left, int16_t right) {
  const Battery::Level level = Battery::level(battery);
  if (level == Battery::Level::Critical) {
    constexpr int16_t top = 42, height = 19;
    const int16_t body = drawBatteryShell(left, top, right, height, true);
    drawText("Charge battery  " + String(battery.percent) + "%", (left + body) / 2,
             top + 15, &FreeSansBold9pt7b, Align::Center, 1, 1);
    return;
  }
  if (level == Battery::Level::Low) {
    constexpr int16_t top = 42, height = 19;
    const int16_t body = drawBatteryShell(left, top, right, height, false);
    const int16_t fill = Battery::fillWidth(body - left - 8, battery.percent, 6);
    canvas.fillRect(left + 4, top + 4, fill, height - 8, 0);
    drawText(String(battery.percent) + "% left", body - 8, top + 15, &FreeSansBold9pt7b,
             Align::Right);
    return;
  }
  constexpr int16_t top = 46, height = 10;
  const int16_t body = drawBatteryShell(left, top, right, height, false);
  const int16_t fill = Battery::fillWidth(body - left - 4, battery.percent);
  if (fill > 0) canvas.fillRect(left + 2, top + 2, fill, height - 4, 0);
}

static void drawChargingBolt(int16_t right, int16_t mid) {
  const int16_t x = right - 12;
  canvas.fillTriangle(x + 8, mid - 11, x, mid + 2, x + 6, mid + 2, 0);
  canvas.fillTriangle(x + 5, mid - 2, x + 11, mid - 2, x + 3, mid + 11, 0);
}

static void drawSteadyBadge() {
  constexpr int16_t left = 28;
  const String label = "Steady - 1 wake skipped";
  canvas.drawRoundRect(left, 4, 14, 10, 2, 0);
  canvas.drawFastHLine(left + 3, 8, 8, 0);
  canvas.drawFastHLine(left + 3, 10, 8, 0);
  drawText(label, left + 19, 13, &FreeSansBold9pt7b);
}

static void drawHeader(const WeatherReport &weather, const char *title,
                       const Battery::Reading &battery, const FetchStatus &fetch,
                       const Calendar::Events &events, bool steadySkip) {
  const int16_t titleEnd = drawText(title, 28, 36, &FreeSansBold12pt7b);
  int16_t dateStart = W - 28, dateEnd = W - 28;
  // A failed refresh names its cause and the next retry; the date keeps the
  // time of the last successful weather fetch.
  if (fetch.status != Schedule::Status::Ok)
    dateStart = dateEnd = drawFetchStatus(fetch, W - 28, 36) - 16;
  if (weather.available) {
    const String updated = weather.fetchedAt.length() >= 16 ?
        longDate(weather.fetchedAt) + "   " + weather.fetchedAt.substring(11, 16) :
        String("Fetch time unknown");
    const int16_t right = W - 28;
    if (fetch.status != Schedule::Status::Ok) {
    } else if (weather.stale) {
      drawStaleBadge(right, 36);
      dateEnd = right - textWidth("OFFLINE - LAST DATA", &FreeSansBold9pt7b) - 40;
    }
    drawText(updated, dateEnd, 36, &FreeSans12pt7b, Align::Right);
    dateStart = dateEnd - textWidth(updated, &FreeSans12pt7b);
  }
  // Without a date the gauge keeps a fixed width at the right of the rule.
  const int16_t gaugeLeft = dateEnd - dateStart >= 120 ? dateStart : dateEnd - 180;
  if (Battery::known(battery)) {
    dateStart = min(dateStart, gaugeLeft);
    // Only a charging bolt takes title-row space; low warnings live in the gauge.
    if (battery.charging) {
      drawChargingBolt(dateStart - 14, 28);
      dateStart -= 14 + 12;
    }
  }
  drawHeaderStatus(weather, DeviceProfile::CALENDAR ? &events : nullptr, titleEnd, dateStart);
  if (steadySkip) drawSteadyBadge();
  canvas.fillRect(28, 50, W - 56, 2, 0);
  if (Battery::known(battery)) drawBatteryGauge(battery, gaugeLeft, dateEnd);
}

// The top bar shared by every dashboard; only the title on the left differs.
void drawTopBar(const Dashboard &data, const char *title) {
  drawHeader(data.weather, title, data.battery, data.fetch, data.events, data.steadyWakeAt > 0);
}
