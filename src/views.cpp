// The table of dashboard views: each Navigation::View's name and drawing, plus
// the wrappers that draw the digest views (sport_view, surf_view, trends_view).
#include "views.h"

#include "app_state.h"
#include "config.h"
#include "diary_store.h"
#include "fonts.h"
#include "markets_view.h"
#include "navigation.h"
#include "prediction_view.h"
#include "schedule.h"
#include "sport_view.h"
#include "surf.h"
#include "surf_view.h"
#include "tech_view.h"
#include "then_here_store.h"
#include "then_here_view.h"
#include "trends_view.h"
#include "weather_screens.h"
#include "wsl_view.h"

static void drawSportView(const Dashboard &data) {
  drawTopBar(data, "ATP TOUR");
  const int64_t now = time(nullptr);
  const SportView::Fonts fonts = {&FreeSans12pt7b, &FreeSansBold12pt7b, &FreeSansBold18pt7b,
                                  &FreeSansBold24pt7b};
  SportView::draw(canvas, data.sport, data.feedProblems.sport, fonts,
                  Schedule::clockValid(now) ? now : 0,
                  DeviceProfile::ZONE.offset(now));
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
                 DeviceProfile::ZONE.offset(now));
}

static void drawTrendsView(const Dashboard &data) {
  drawTopBar(data, "TRENDS");
  const TrendsView::Fonts fonts = {&FreeSans12pt7b, &FreeSansBold12pt7b,
                                   &FreeSansBold18pt7b, &FreeSansBold24pt7b,
                                   &HebrewSansFont};
  const int64_t now = time(nullptr);
  TrendsView::draw(canvas, data.trends, data.feedProblems.trends, fonts,
                   Schedule::clockValid(now) ? now : 0,
                   DeviceProfile::ZONE.offset(now));
}

static void drawPredictionView(const Dashboard &data) {
  drawTopBar(data, "PREDICTION MARKETS");
  const int64_t now = time(nullptr);
  PredictionView::draw(canvas, data.prediction, data.feedProblems.prediction,
                       Schedule::clockValid(now) ? now : 0,
                       DeviceProfile::ZONE.offset(now));
}

static void drawMarketsView(const Dashboard &data) {
  drawTopBar(data, "MARKETS");
  const int64_t now = time(nullptr);
  MarketsView::draw(canvas, data.markets, data.feedProblems.markets,
                    Schedule::clockValid(now) ? now : 0,
                    DeviceProfile::ZONE.offset(now));
}

static void drawTechView(const Dashboard &data) {
  drawTopBar(data, "TECH & AI");
  const int64_t now = time(nullptr);
  TechView::draw(canvas, data.tech, data.feedProblems.tech, Schedule::clockValid(now) ? now : 0,
                 DeviceProfile::ZONE.offset(now));
}

static void drawWslView(const Dashboard &data) {
  drawTopBar(data, "WSL TOUR");
  const int64_t now = time(nullptr);
  WslView::draw(canvas, data.wsl, data.feedProblems.wsl, Schedule::clockValid(now) ? now : 0);
}

static void drawDiary(const Dashboard &data) {
  drawTopBar(data, "X3 DIARY");
  DiaryStore::draw(data.battery, diarySession);
}

static uint8_t shownPage;  // Set by drawView for the paged Gazette.

static void drawThenHere(const Dashboard &data) {
  drawTopBar(data, "");
  const int64_t now = time(nullptr);
  ThenHereView::draw(data, ThenHereStore::photo(data.thenHere.photo), shownPage,
                     Schedule::clockValid(now) ? now : 0);
}

// One row per Navigation::View, in enum order. emulator.py finds views by these
// names in the serial log, so keep them stable.
struct ViewEntry {
  Navigation::View view;
  const char *name;
  void (*draw)(const Dashboard &data);
};

static constexpr ViewEntry VIEWS[] = {
    {Navigation::View::Dashboard, "Weather", drawDashboard},
    {Navigation::View::Hourly, "Hourly", drawHourlyView},
    {Navigation::View::Sport, "Sport", drawSportView},
    {Navigation::View::Surf, "Surf", drawSurfView},
    {Navigation::View::Outside, "Outside", drawOutsideView},
    {Navigation::View::Trends, "Trends", drawTrendsView},
    {Navigation::View::Prediction, "Prediction", drawPredictionView},
    {Navigation::View::Markets, "Markets", drawMarketsView},
    {Navigation::View::Tech, "Tech", drawTechView},
    {Navigation::View::Wsl, "Wsl", drawWslView},
    {Navigation::View::Diary, "Diary", drawDiary},
    {Navigation::View::ThenHere, "ThenHere", drawThenHere},
};
static constexpr size_t VIEW_COUNT = sizeof(VIEWS) / sizeof(VIEWS[0]);

static constexpr bool listedInOrder() {
  for (size_t i = 0; i < VIEW_COUNT; i++)
    if (static_cast<size_t>(VIEWS[i].view) != i) return false;
  return VIEW_COUNT == static_cast<size_t>(Navigation::View::Count);
}
static_assert(listedInOrder(), "VIEWS must list every Navigation::View in enum order");

static const ViewEntry *entry(Navigation::View view) {
  const size_t index = static_cast<size_t>(view);
  return index < VIEW_COUNT ? &VIEWS[index] : nullptr;
}

void drawView(const Dashboard &data, Navigation::View view, uint8_t page) {
  shownPage = page;
  if (const ViewEntry *found = entry(view)) found->draw(data);
}

uint8_t viewPages(const Dashboard &data, Navigation::View view) {
  if (view != Navigation::View::ThenHere) return 1;
  ThenHere::Section list[ThenHere::SECTIONS];
  const uint8_t count =
      ThenHere::sections(data.thenHere, ThenHereStore::photo(data.thenHere.photo), list);
  return count ? count : 1;
}

const char *viewName(Navigation::View view) {
  const ViewEntry *found = entry(view);
  return found ? found->name : "Unknown";
}
