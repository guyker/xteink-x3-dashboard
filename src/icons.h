#pragma once

#include <Adafruit_GFX.h>
#include "calendar_events.h"
#include "outdoor_activity.h"
#include "weather_codes.h"

// Icons are designed on a 24x24 grid and scaled to `size` pixels.
struct IconGrid {
  int16_t x, y;
  float s;
  int16_t px(float u) const { return x + lroundf(u * s); }
  int16_t py(float v) const { return y + lroundf(v * s); }
  int16_t len(float u) const { return max<int16_t>(1, lroundf(u * s)); }
};

enum class SolarEvent : uint8_t { Dawn, Sunrise, Sunset };

void drawSun(const IconGrid &g, float cx, float cy, float r);
void drawMoon(const IconGrid &g, float cx, float cy, float r);
void drawCloud(const IconGrid &g, float dy);
void drawWeatherIcon(WeatherCodes::Family family, bool isDay, int16_t x, int16_t y, int16_t size, WeatherCodes::Severity severity = WeatherCodes::Severity::Moderate, bool freezing = false, WeatherCodes::Hail hail = WeatherCodes::Hail::None);
void drawWeatherIcon(int code, bool isDay, int16_t x, int16_t y, int16_t size);
void drawStarOfDavid(Adafruit_GFX &g, int16_t cx, int16_t cy, int16_t r, uint16_t ink);
void drawEventIcon(Adafruit_GFX &g, Calendar::Icon icon, int16_t x, int16_t y, uint16_t ink = 0);
void drawSmallEventIcon(Calendar::Icon icon, int16_t x, int16_t y, int16_t size);
void drawTrendTriangle(int16_t x, int16_t mid, bool rising);
const char *solarEventText(SolarEvent event);
void drawSolarEvent(SolarEvent event, int16_t x, int16_t y);
void drawOutdoorIcon(OutdoorActivity::Status status, int16_t x, int16_t y, float scale = 1);
const char *temperatureTagText(OutdoorActivity::TemperatureTag tag);
void drawMiniIcon(int kind, int16_t x, int16_t y, int16_t size = 18);
