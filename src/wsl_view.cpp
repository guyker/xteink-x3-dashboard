// The WSL waiting window, next stops, season context and progress strip.
#include "wsl_view.h"

#include "config.h"
#include "fonts.h"
#include "schedule.h"

namespace WslView {
namespace {
constexpr int LEFT = 28, RIGHT = 764, GAP = 16, CARD = 234;
constexpr int UPCOMING = LEFT + CARD + GAP, NOTE = UPCOMING + CARD + GAP;
constexpr int TOP = 155, BOTTOM = 390;

void text(Adafruit_GFX &g, const GFXfont &font, int x, int y, const char *value,
          uint16_t color = 0) {
  g.setFont(&font);
  g.setTextColor(color);
  g.setCursor(x, y);
  g.print(value);
}

void card(Adafruit_GFX &g, int x, const char *title) {
  g.drawRect(x, TOP, CARD, BOTTOM - TOP, 0);
  g.fillRect(x, TOP, CARD, 34, 0);
  text(g, FreeSansBold12pt7b, x + 12, TOP + 24, title, 1);
}

void name(Adafruit_GFX &g, int x, int y, const char *value) {
  for (const GFXfont *font : {&FreeSansBold18pt7b, &FreeSansBold12pt7b}) {
    int16_t x1, y1;
    uint16_t width, height;
    g.setFont(font);
    g.getTextBounds(value, 0, 0, &x1, &y1, &width, &height);
    if (x1 + width <= CARD - 24) {
      text(g, *font, x, y, value);
      return;
    }
  }
  char shortName[Wsl::NAME + 3];
  snprintf(shortName, sizeof(shortName), "%s", value);
  for (size_t n = strlen(value); n > 0; n--) {
    strcpy(shortName + n, "...");
    int16_t x1, y1;
    uint16_t width, height;
    g.getTextBounds(shortName, 0, 0, &x1, &y1, &width, &height);
    if (x1 + width <= CARD - 24) {
      text(g, FreeSansBold12pt7b, x, y, shortName);
      return;
    }
  }
}

void dates(const Wsl::Stop &stop, char *out, size_t size) {
  char first[12], last[12];
  Sport::dateLabel(stop.firstDay, first, sizeof(first));
  Sport::dateLabel(stop.lastDay, last, sizeof(last));
  if (stop.firstDay == stop.lastDay) snprintf(out, size, "%s", first);
  else if (!strncmp(first, last, 3)) snprintf(out, size, "%s - %s", first, last + 4);
  else snprintf(out, size, "%s - %s", first, last);
}

void seasonStrip(Adafruit_GFX &g, const Wsl::Report &report, Wsl::Position pos) {
  constexpr int START = LEFT + 22, END = RIGHT - 22, Y = 451;
  char label[36];
  if (pos.phase == Wsl::Phase::Unknown) snprintf(label, sizeof(label), "SEASON / CLOCK NOT SET");
  else snprintf(label, sizeof(label), "SEASON / %u OF %u WINDOWS CLOSED", pos.index, report.count);
  text(g, FreeSansBold12pt7b, LEFT, 425, label);
  if (report.count > 1) g.drawFastHLine(START, Y, END - START, 0);
  for (uint8_t i = 0; i < report.count; i++) {
    const int x = report.count == 1 ? START : START + i * (END - START) / (report.count - 1);
    g.fillCircle(x, Y, 5, i < pos.index ? 0 : 1);
    if (pos.phase != Wsl::Phase::Unknown && i == pos.index) g.drawCircle(x, Y, 8, 0);
    g.drawCircle(x, Y, 5, 0);
    char number[4];
    snprintf(number, sizeof(number), "%02u", static_cast<unsigned>(i) + 1);
    text(g, FreeSansBold12pt7b, x - 13, Y + 30, number);
  }
}
}  // namespace

void draw(Adafruit_GFX &g, const Wsl::Report &report, Sport::Problem problem, int64_t now) {
  g.setTextWrap(false);
  if (!report.available) {
    const char *reason = problem == Sport::Problem::NotFound ? "Calendar not published yet" :
                         problem == Sport::Problem::BadData ? "Invalid calendar data" :
                         problem == Sport::Problem::NoNetwork ? "No network" :
                         problem == Sport::Problem::Unavailable ? "Calendar feed unavailable" :
                         "Calendar not loaded yet";
    text(g, FreeSansBold24pt7b, LEFT, 106, "WSL calendar unavailable");
    text(g, FreeSans12pt7b, LEFT, 153, reason);
    return;
  }

  const auto pos = Wsl::position(report, now);
  const bool ended = pos.phase == Wsl::Phase::Ended;
  const bool open = pos.phase == Wsl::Phase::Open;
  const auto &stop = report.stops[ended ? report.count - 1 : pos.index];
  text(g, FreeSansBold24pt7b, LEFT, 106, ended ? "Season complete" : stop.name);
  char label[80];
  snprintf(label, sizeof(label), "%u MEN'S CHAMPIONSHIP TOUR", report.year);
  text(g, FreeSansBold12pt7b, LEFT, 136, label);

  card(g, LEFT, ended ? "FINAL WINDOW" : open ? "WINDOW OPEN" :
       pos.phase == Wsl::Phase::Unknown ? "FIRST WINDOW" : "NEXT WINDOW");
  const int x = LEFT + 12;
  snprintf(label, sizeof(label), "STOP %02u / %02u", ended ? report.count : pos.index + 1,
           report.count);
  text(g, FreeSansBold12pt7b, x, 227, label);
  dates(stop, label, sizeof(label));
  text(g, FreeSansBold12pt7b, x, 272, label);
  text(g, FreeSans12pt7b, x, 305, stop.place);
  text(g, FreeSans12pt7b, x, 345, ended ? "Dates concluded" :
       open ? "Not a live status" : "Not a heat start");
  if (pos.phase == Wsl::Phase::Unknown) text(g, FreeSans12pt7b, x, 374, "Clock unavailable");

  card(g, UPCOMING, "COMING UP");
  if (static_cast<unsigned>(pos.index) + 1 >= report.count)
    text(g, FreeSans12pt7b, UPCOMING + 12, 233, "No later stops");
  for (unsigned i = pos.index + 1, row = 0; i < report.count && row < 3; i++, row++) {
    const int y = 219 + row * 62;
    name(g, UPCOMING + 12, y, report.stops[i].name);
    dates(report.stops[i], label, sizeof(label));
    text(g, FreeSans12pt7b, UPCOMING + 12, y + 26, label);
    if (row < 2 && i + 1 < report.count) g.drawFastHLine(UPCOMING + 12, y + 37, CARD - 24, 0);
  }

  card(g, NOTE, "SEASON NOTE");
  const int nx = NOTE + 12;
  if (report.counted) {
    snprintf(label, sizeof(label), "Best %u of %u", report.counted, report.count);
    text(g, FreeSansBold18pt7b, nx, 234, label);
    text(g, FreeSans12pt7b, nx, 263, "results count");
  }
  if (report.finalePoints) {
    snprintf(label, sizeof(label), "Up to %u pts", report.finalePoints);
    name(g, nx, report.counted ? 328 : 234, label);
    text(g, FreeSans12pt7b, nx, report.counted ? 357 : 263, "at the final stop");
  }
  if (!report.counted && !report.finalePoints)
    text(g, FreeSans12pt7b, nx, 233, "Published dates only");

  seasonStrip(g, report, pos);
  g.drawFastHLine(LEFT, 492, RIGHT - LEFT, 0);
  text(g, FreeSans12pt7b, LEFT, 518, "Venue-local dates  /  Curated calendar");
  const bool old = now > 0 && Sport::stale(now, report.fetchedAt, report.generated,
      Schedule::staleAfter(Schedule::Feed::Wsl, report.fetchedAt, DeviceProfile::ZONE));
  if (old || problem != Sport::Problem::None)
    text(g, FreeSansBold12pt7b, 624, 518, old ? "OLD DATA" : "CACHED");
}
}  // namespace WslView
