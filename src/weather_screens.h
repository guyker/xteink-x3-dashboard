// Internal header of the weather screens (top_bar, timeline_chart,
// weather_panels, weather_view and hourly_screen): their shared layout and the
// functions one of them calls in another.
#pragma once

#include "dashboard.h"
#include "draw_common.h"
#include "icons.h"

void drawTopBar(const Dashboard &data, const char *title);

void drawTimeline(const Dashboard &data, int16_t chartTop, int16_t laneStart, int16_t bottom);

static constexpr int16_t PANEL_LEFT = 410, PANEL_TOP = 62, PANEL_BOTTOM = 252, PANEL_RADIUS = 18;

static constexpr int16_t ALERT_TOP = 262, ALERT_HEIGHT = 30, ALERT_GAP = 8;

static constexpr int16_t BAND_TOP = 300, CHART_RULE = 354, CHART_BOTTOM = 468;

// Taller "poster" cards spanning the alert row and the band, used when the alerts
// end before them: line 1 = large name + rain chance, line 2 = large icon beside a
// large high with the low under it.
static constexpr int16_t POSTER_GAP = 22, POSTER_ALERT_SPACE = 16;

void drawOutdoorPanel(const Dashboard &data, bool expanded = false);
bool outsideFeelsInVerdict(const Dashboard &data);
int16_t drawAlertBar(const Dashboard &data, bool draw = true, bool *none = nullptr, int16_t top = ALERT_TOP, bool tall = false);
uint8_t sunDayIndex(const WeatherReport &weather);
int16_t drawDayCards(const WeatherReport &weather, const Calendar::Events &events, int16_t top);
int16_t posterLeft(const WeatherReport &weather, const Calendar::Events &events);
int16_t drawPosterCards(const WeatherReport &weather, const Calendar::Events &events, int16_t top, int16_t bottom);
void drawOutsideTiles(const Dashboard &data);
// Next change, hourly rain, tomorrow's range or sun times after the alert cards.
void drawAlertFill(const Dashboard &data, int64_t now, int16_t left, int16_t right, int16_t top);
// Black warning triangle with a white "!" centred on (cx, mid), as on the metric gauges.
void drawWarningMarker(int16_t cx, int16_t mid, int16_t half = 11);
// Severe sign: an `ink` octagon with a "!" in the other colour.
void drawSevereMarker(int16_t cx, int16_t mid, int16_t half, uint16_t ink = 0);
// The alert type's 8x8 pictogram, `scale` px per dot, centred on (cx, cy): white
// on black for severe, else black on a white square.
void drawAlertPictogram(Insights::AlertIcon kind, int16_t cx, int16_t cy, bool severe,
                        int16_t scale = 3);
// Light dotted fill (one pixel in eight) for a warning's background.
void fillDots(int16_t x0, int16_t y0, int16_t x1, int16_t y1);
bool drawBand(const Dashboard &data, int16_t top, bool tall, int16_t alertEnd, bool noWarnings);

void drawDashboard(const Dashboard &data);
void drawOutsideView(const Dashboard &data);

void drawHourlyView(const Dashboard &data);
