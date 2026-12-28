// Selects the drawing for each Navigation view.
#include "views.h"

#include "app_state.h"
#include "fonts.h"
#include "navigation.h"
#include "schedule.h"
#include "sport_view.h"
#include "surf.h"
#include "surf_view.h"
#include "trends_view.h"
#include "weather_screens.h"

static void drawSportView(const Dashboard &data) {
  drawTopBar(data, "ATP TOUR");
  const int64_t now = time(nullptr);
  const SportView::Fonts fonts = {&FreeSans12pt7b, &FreeSansBold12pt7b, &FreeSansBold18pt7b,
                                  &FreeSansBold24pt7b};
  SportView::draw(canvas, data.sport, data.feedProblems.sport, fonts,
                  Schedule::clockValid(now) ? now : 0,
                  data.weather.available ? utcOffset(data.weather, -1) : scheduleOffset);
}

static void drawSurfView(const Dashboard &data) {
  char title[Surf::PLACE + 8];
  snprintf(title, sizeof(title), "SURF%s%s", data.surf.place[0] ? " - " : "", data.surf.place);
  drawTopBar(data, title);
  const int64_t now = time(nullptr);
  const SurfView::Fonts fonts = {&FreeSans9pt7b, &FreeSansBold9pt7b, &FreeSans12pt7b,
                                 &FreeSansBold12pt7b, &FreeSansBold18pt7b};
  SurfView::draw(canvas, data.surf, data.feedProblems.surf, fonts,
                 Schedule::clockValid(now) ? now : 0,
                 data.weather.available ? utcOffset(data.weather, -1) : scheduleOffset);
}

static void drawTrendsView(const Dashboard &data) {
  drawTopBar(data, "TRENDS");
  const TrendsView::Fonts fonts = {&FreeSans12pt7b, &FreeSansBold12pt7b,
                                   &FreeSansBold18pt7b, &FreeSansBold24pt7b,
                                   &HebrewSansFont};
  const int64_t now = time(nullptr);
  TrendsView::draw(canvas, data.trends, data.feedProblems.trends, fonts,
                   Schedule::clockValid(now) ? now : 0,
                   data.weather.available ? utcOffset(data.weather, -1) : scheduleOffset);
}

// Draws the view selected with the buttons in Navigation.
void drawView(const Dashboard &data, Navigation::View view) {
  switch (view) {
    case Navigation::View::Dashboard: drawDashboard(data); break;
    case Navigation::View::Outside: drawOutsideView(data); break;
    case Navigation::View::Hourly: drawHourlyView(data); break;
    case Navigation::View::Sport: drawSportView(data); break;
    case Navigation::View::Surf: drawSurfView(data); break;
    case Navigation::View::Trends: drawTrendsView(data); break;
  }
}

const char *viewName(Navigation::View view) {
  switch (view) {
    case Navigation::View::Dashboard: return "Weather";
    case Navigation::View::Outside: return "Outside";
    case Navigation::View::Hourly: return "Hourly";
    case Navigation::View::Sport: return "Sport";
    case Navigation::View::Surf: return "Surf";
    case Navigation::View::Trends: return "Trends";
  }
  return "Unknown";
}
