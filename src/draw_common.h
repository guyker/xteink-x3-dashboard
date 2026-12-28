// Shared drawing helpers. Every dashboard draws on `canvas`, a 1-bit landscape
// frame whose buffer is the panel's frame buffer (see landscape.h).
#pragma once

#include <Adafruit_GFX.h>
#include <Arduino.h>
#include "calendar_events.h"
#include "config.h"
#include "dashboard.h"
#include "moon.h"

class PanelCanvas : public GFXcanvas1 {
 public:
  PanelCanvas() : GFXcanvas1(W, H, false) {}
  void useBuffer(uint8_t *frame) { buffer = frame; }
};

extern PanelCanvas canvas;

enum class Align : uint8_t { Left, Center, Right };

static constexpr int16_t degreeGap(int16_t ring) { return ring / 2 + 2; }

const char *weekdayName(const String &date);
String longDate(const String &timestamp);
int16_t textWidth(const String &text, const GFXfont *font, uint8_t size = 1);
int16_t alignedX(int16_t x, int16_t width, Align align);
int16_t drawText(const String &text, int16_t x, int16_t y, const GFXfont *font, Align align = Align::Left, uint8_t size = 1, uint16_t color = 0);
int16_t capHeight(const GFXfont *font, uint8_t size);
int16_t drawTemperature(float celsius, int16_t x, int16_t y, const GFXfont *font, Align align = Align::Left, uint8_t size = 1, int16_t ring = 4);
void thickLine(float x0, float y0, float x1, float y1, float width, uint16_t color = 0);
void drawNoWifi(int16_t x, int16_t y);
void drawNoData(int16_t x, int16_t y);
int16_t drawFetchStatus(const FetchStatus &fetch, const WeatherReport &weather, int16_t right, int16_t baseline);
void drawStaleBadge(int16_t right, int16_t baseline);
void drawMoonDisc(int16_t cx, int16_t cy, int16_t r, const Moon::Phase &phase);
int utcOffset(const WeatherReport &weather, int64_t local);
void eventText(const Calendar::Event &event, String &text, const GFXfont *&font);
