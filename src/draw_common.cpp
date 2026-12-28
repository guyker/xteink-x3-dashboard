// Canvas, text and status helpers shared by every dashboard drawing.
#include "draw_common.h"

#include "app_state.h"
#include "calendar_events.h"
#include "data_parse.h"
#include "fonts.h"
#include "moon.h"
#include "schedule.h"
#include "timeline.h"

PanelCanvas canvas;

const char *weekdayName(const String &date) {
  static const char *days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  const int day = date.length() >= 10 ? DataParse::weekday(date.c_str()) : -1;
  return day < 0 ? "---" : days[day];
}

// "Thu 24 Dec" from an ISO timestamp.
String longDate(const String &timestamp) {
  static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (timestamp.length() < 10) return "";
  const int month = timestamp.substring(5, 7).toInt();
  if (month < 1 || month > 12) return "";
  return String(weekdayName(timestamp)) + " " +
         String(timestamp.substring(8, 10).toInt()) + " " + months[month - 1];
}

int16_t textWidth(const String &text, const GFXfont *font, uint8_t size) {
  canvas.setFont(font);
  canvas.setTextSize(size);
  int16_t x1, y1;
  uint16_t w, h;
  canvas.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  return x1 + w;
}

int16_t alignedX(int16_t x, int16_t width, Align align) {
  return align == Align::Left ? x : align == Align::Center ? x - width / 2 : x - width;
}

// Draws text with its baseline at y; returns the x after the text.
int16_t drawText(const String &text, int16_t x, int16_t y,
                 const GFXfont *font, Align align,
                 uint8_t size, uint16_t color) {
  const int16_t width = textWidth(text, font, size);
  const int16_t left = alignedX(x, width, align);
  canvas.setTextColor(color);
  canvas.setCursor(left, y);
  canvas.print(text);
  return canvas.getCursorX();
}

int16_t capHeight(const GFXfont *font, uint8_t size) {
  canvas.setFont(font);
  canvas.setTextSize(size);
  int16_t x1, y1;
  uint16_t w, h;
  canvas.getTextBounds("8", 0, 0, &x1, &y1, &w, &h);
  return -y1;
}

// A whole-degree temperature with a drawn degree ring (the fonts are ASCII only).
int16_t drawTemperature(float celsius, int16_t x, int16_t y,
                        const GFXfont *font, Align align,
                        uint8_t size, int16_t ring) {
  const String digits = String(static_cast<long>(lroundf(celsius)));
  const int16_t digitWidth = textWidth(digits, font, size);
  const int16_t gap = degreeGap(ring);
  const int16_t width = digitWidth + gap + ring * 2;
  const int16_t left = alignedX(x, width, align);
  drawText(digits, left, y, font, Align::Left, size);
  const int16_t cx = left + digitWidth + gap + ring, cy = y - capHeight(font, size) + ring;
  const int16_t thickness = ring >= 6 ? ring / 3 : 1;
  for (int16_t t = 0; t <= thickness; t++) canvas.drawCircle(cx, cy, ring - t, 0);
  return left + width;
}

void thickLine(float x0, float y0, float x1, float y1, float width,
               uint16_t color) {
  const float dx = x1 - x0, dy = y1 - y0;
  const float length = sqrtf(dx * dx + dy * dy);
  const float r = width / 2;
  if (length < 0.5f) {
    canvas.fillCircle(lroundf(x0), lroundf(y0), lroundf(r), color);
    return;
  }
  const float nx = -dy / length * r, ny = dx / length * r;
  canvas.fillTriangle(lroundf(x0 + nx), lroundf(y0 + ny), lroundf(x1 + nx),
                      lroundf(y1 + ny), lroundf(x1 - nx), lroundf(y1 - ny), color);
  canvas.fillTriangle(lroundf(x0 + nx), lroundf(y0 + ny), lroundf(x1 - nx),
                      lroundf(y1 - ny), lroundf(x0 - nx), lroundf(y0 - ny), color);
  canvas.fillCircle(lroundf(x0), lroundf(y0), lroundf(r), color);
  canvas.fillCircle(lroundf(x1), lroundf(y1), lroundf(r), color);
}

// Wi-Fi arcs with a slash, about 22 px wide; (x, y) is the dot at the bottom centre.
void drawNoWifi(int16_t x, int16_t y) {
  for (int16_t dy = -16; dy <= 0; dy++)
    for (int16_t dx = -16; dx <= 16; dx++) {
      const int16_t d2 = dx * dx + dy * dy;
      if (abs(dx) > -dy) continue;  // Keep the 90 degree wedge above the dot.
      for (int16_t r : {6, 11, 16})
        if (d2 >= (r - 2) * (r - 2) && d2 <= r * r) canvas.drawPixel(x + dx, y + dy, 0);
    }
  canvas.fillCircle(x, y - 1, 2, 0);
  thickLine(x - 12, y - 16, x + 10, y + 2, 5, 1);
  thickLine(x - 12, y - 16, x + 10, y + 2, 2, 0);
}

// A filled cloud with a white cross, about 26 px wide; (x, y) is its top-left.
void drawNoData(int16_t x, int16_t y) {
  canvas.fillCircle(x + 7, y + 10, 6, 0);
  canvas.fillCircle(x + 13, y + 7, 7, 0);
  canvas.fillCircle(x + 19, y + 10, 6, 0);
  canvas.fillRect(x + 7, y + 10, 13, 7, 0);
  thickLine(x + 10, y + 7, x + 16, y + 13, 2, 1);
  thickLine(x + 16, y + 7, x + 10, y + 13, 2, 1);
}

// Header text after a failed refresh: "No Wi-Fi, retry 12:05" with its icon,
// right-aligned at `right`. Returns its left edge.
int16_t drawFetchStatus(const FetchStatus &fetch, const WeatherReport &weather,
                        int16_t right, int16_t baseline) {
  const bool network = fetch.status == Schedule::Status::NoNetwork;
  String text = network ? "No Wi-Fi, retry " :
      fetch.status == Schedule::Status::WorkerUnavailable ? "Refresh unavailable, retry " :
                                                           "No data, retry ";
  if (fetch.retryAt > 0) {
    // The offset on the retry's own day, which can differ across a DST change.
    const int64_t utc = fetch.retryAt / 60;
    const int64_t local = utc + utcOffset(weather, utc + scheduleOffset);
    char clock[6];
    snprintf(clock, sizeof(clock), "%02d:%02d", static_cast<int>(local / 60 % 24),
             static_cast<int>(local % 60));
    text += clock;
  } else {
    text += "in " + String((fetch.retryIn + 59) / 60) + " min";
  }
  const int16_t textLeft = right - textWidth(text, &FreeSans12pt7b);
  drawText(text, right, baseline, &FreeSans12pt7b, Align::Right);
  if (network) drawNoWifi(textLeft - 18, baseline + 1);
  else drawNoData(textLeft - 32, baseline - 17);
  return textLeft - 34;
}

void drawStaleBadge(int16_t right, int16_t baseline) {
  const String label = "OFFLINE - LAST DATA";
  const int16_t width = textWidth(label, &FreeSansBold9pt7b) + 20;
  canvas.fillRoundRect(right - width, baseline - 17, width, 24, 12, 0);
  drawText(label, right - 10, baseline, &FreeSansBold9pt7b, Align::Right, 1, 1);
}

// Sunlit part white, shadow black, lit limb on the right while waxing
// (as seen from the northern hemisphere).
void drawMoonDisc(int16_t cx, int16_t cy, int16_t r, const Moon::Phase &phase) {
  for (int16_t dy = -r; dy <= r; dy++) {
    const float limb = sqrtf(static_cast<float>(r * r - dy * dy));
    const float terminator = limb * (1 - 2 * phase.illuminated);
    for (int16_t dx = -r; dx <= r; dx++) {
      if (dx * dx + dy * dy > r * r) continue;
      const float x = phase.waxing ? dx : -dx;
      if (x + 0.5f <= terminator) canvas.drawPixel(cx + dx, cy + dy, 0);
    }
  }
  canvas.drawCircle(cx, cy, r, 0);
  canvas.drawCircle(cx, cy, r - 1, 0);
}

// Local-to-UTC offset in minutes (DST included) from the forecast day of
// `local`, else any forecast day; Israel standard time without sun data.
int utcOffset(const WeatherReport &weather, int64_t local) {
  const Timeline::SunDay *day = Timeline::sunDayAt(weather.sun, FORECAST_DAYS, local);
  for (uint8_t i = 0; !day && i < FORECAST_DAYS; i++)
    if (weather.sun[i].available()) day = &weather.sun[i];
  return day ? Timeline::utcOffsetMinutes(*day, LOCATION_LONGITUDE) : 120;
}

// Text for a calendar event: Hebrew for Jewish and Israeli days, else English.
void eventText(const Calendar::Event &event, String &text, const GFXfont *&font) {
  if (event.hebrew[0]) {
    text = event.hebrew;
    font = &HebrewSansFont;
  } else {
    text = event.title;
    font = &FreeSans12pt7b;
  }
}
