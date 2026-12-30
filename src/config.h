// Build-time configuration: X3 pins, X3_* options, location and feed URLs.
// Override an X3_* option with -D in platformio.ini build_flags.
#pragma once

#include <driver/gpio.h>
#include <stddef.h>
#include <stdint.h>
#include "calendar_events.h"
#include "landscape.h"

// Xteink X3 panel (792x528 glass), pins from the eink-qemu X3 machine.
static const int PIN_CS = 21, PIN_DC = 4, PIN_RST = 5, PIN_BUSY = 6;
static const int PIN_SCK = 8, PIN_MOSI = 10, PIN_POWER = 3;
// BQ27220 fuel gauge bus, shared with the DS3231 RTC and QMI8658 IMU.
static const int PIN_I2C_SDA = 20, PIN_I2C_SCL = 0;
// GPIO13 keeps the X3 on battery power (see docs/knowledge/K-001). It is the X4's
// battery MOSFET latch; the pinned FreeInk X3 profile calls it the SD-card rail.
// On one X3 on battery, sleeping with it unheld powered the board off, so Power
// then cold-booted it; held HIGH through sleep, timer and Power wakes came back
// from deep sleep with RTC memory intact. Never drive it LOW: that cuts power.
static const gpio_num_t PIN_POWER_LATCH = GPIO_NUM_13;
static const int GLASS_W = 792, GLASS_H = 528;
static const int W = Landscape::WIDTH, H = Landscape::HEIGHT;

#ifndef X3_SLEEP_SECONDS
#define X3_SLEEP_SECONDS 900
#endif
// 1: hold PIN_POWER_LATCH HIGH from boot through deep sleep, so the board stays
// powered on battery; 0: leave GPIO13 undriven (only for experiments on USB).
#ifndef X3_HOLD_POWER_LATCH
#define X3_HOLD_POWER_LATCH 1
#endif
#ifndef X3_INTERACTIVE_IDLE_MS
#define X3_INTERACTIVE_IDLE_MS 30000
#endif
// 1: a Power wake refreshes every dashboard, ignoring paused periods;
// 0: it shows the retained data and leaves updates to the timer.
#ifndef X3_REFRESH_ON_POWER
#define X3_REFRESH_ON_POWER 0
#endif
// 0: the device is turned counter-clockwise from portrait; 1: clockwise.
#ifndef X3_ROTATE_CLOCKWISE
#define X3_ROTATE_CLOCKWISE 0
#endif
// Friday and Saturday get a header glyph for the part of the day. The set is
// chosen at build time with X3_WEEKEND_ICON_SET (1-4); 0 disables the icons.
#ifndef X3_WEEKEND_ICON_SET
#define X3_WEEKEND_ICON_SET 1
#endif
static_assert(X3_SLEEP_SECONDS > 0, "Sleep interval must be positive");
#include "wifi_config.h"
static constexpr const char *LOCATION = "KFAR SABA";
static constexpr float LOCATION_LATITUDE = 32.175f;
static constexpr float LOCATION_LONGITUDE = 34.907f;
static constexpr const char *WEATHER_URL =
    "https://api.open-meteo.com/v1/forecast?latitude=32.175&longitude=34.907"
    "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,"
    "precipitation,weather_code,wind_speed_10m,wind_direction_10m,pressure_msl,"
    "wind_gusts_10m,dew_point_2m,wet_bulb_temperature_2m,visibility,uv_index"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min,"
    "precipitation_probability_max,sunrise,sunset,sunshine_duration,daylight_duration"
    "&forecast_days=7&timezone=Asia%2FJerusalem";
static constexpr const char *HOURLY_URL =
    "https://api.open-meteo.com/v1/forecast?latitude=32.175&longitude=34.907"
    "&hourly=temperature_2m,precipitation_probability,weather_code,wind_speed_10m,wind_gusts_10m,"
    "precipitation,uv_index,cloud_cover,cape"
    "&forecast_hours=24&timezone=Asia%2FJerusalem";
static constexpr const char *AIR_QUALITY_URL =
    "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=32.175&longitude=34.907"
    "&current=dust,us_aqi,pm2_5,pm10,us_aqi_pm2_5,us_aqi_pm10,us_aqi_ozone,"
    "us_aqi_nitrogen_dioxide,us_aqi_sulphur_dioxide,us_aqi_carbon_monoxide,"
    "olive_pollen,grass_pollen,birch_pollen,alder_pollen,mugwort_pollen,ragweed_pollen"
    "&hourly=dust,us_aqi&forecast_hours=24&timezone=Asia%2FJerusalem";
static const size_t HTTP_BODY_LIMIT = 24576;
// Hebcal Jewish calendar API over HTTPS (Israel schedule; content CC BY 4.0, Hebcal.com):
// major, minor and modern holidays, minor fasts, Rosh Chodesh and Hebrew dates.
// Its text is drawn on the header, so it is fetched authenticated.
static constexpr const char *HEBCAL_URL =
    "https://www.hebcal.com/hebcal?v=1&cfg=json&maj=on&min=on&mod=on&nx=on&mf=on&i=on"
    "&d=on&leyning=off&start=%s&end=%s";
static constexpr int EVENT_DAYS = Calendar::DATE_DAYS;  // Today and the two day cards.
// ATP digest for the Sport dashboard, built by tools/tennis_digest.py and
// published by .github/workflows/tennis-digest.yml.
#ifndef X3_SPORT_URL
#define X3_SPORT_URL "https://guyker.github.io/xteink-x3-dashboard/tennis.json"
#endif
// Surf digest for the Surf dashboard, built by tools/surf_digest.py and
// published by the same workflow.
#ifndef X3_SURF_URL
#define X3_SURF_URL "https://guyker.github.io/xteink-x3-dashboard/surf.json"
#endif
// Trends digest for the Trends dashboard, built by tools/trends_digest.py and
// published by the same workflow.
#ifndef X3_TRENDS_URL
#define X3_TRENDS_URL "https://guyker.github.io/xteink-x3-dashboard/trends.json"
#endif

#ifndef X3_PREDICTION_URL
#define X3_PREDICTION_URL "https://guyker.github.io/xteink-x3-dashboard/prediction.json"
#endif
// Markets brief for the Markets dashboard, built by tools/markets_digest.py
// (text by Copilot a few times a day) and published by the same workflow.
#ifndef X3_MARKETS_URL
#define X3_MARKETS_URL "https://guyker.github.io/xteink-x3-dashboard/markets.json"
#endif
// Tech & AI brief for the Tech dashboard, built by tools/tech_digest.py (text
// by Copilot twice a day) and published by the same workflow.
#ifndef X3_TECH_URL
#define X3_TECH_URL "https://guyker.github.io/xteink-x3-dashboard/tech.json"
#endif
// The Tech & AI QR code: the story page published with tech.json. Keep it
// short (lowercase, 47 bytes: a 29x29 code) so it stays readable by a phone.
// X3_TECH_QR_SCALE is the pixels per module (3 or 4).
#ifndef X3_TECH_PAGE_URL
#define X3_TECH_PAGE_URL "https://guyker.github.io/xteink-x3-dashboard/t/"
#endif
#ifndef X3_TECH_QR_SCALE
#define X3_TECH_QR_SCALE 3
#endif
// 1 draws the code even when the digest has no story page (phone-scan tests).
#ifndef X3_TECH_QR_ALWAYS
#define X3_TECH_QR_ALWAYS 0
#endif
