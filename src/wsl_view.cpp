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

void name(Adafruit_GFX &g, int x, int y, const char *value, int room = CARD - 24) {
  const bool narrow = room < CARD - 24;
  const auto &small = narrow ? FreeSansBold9pt7b : FreeSansBold12pt7b;
  for (const GFXfont *font : {narrow ? &FreeSansBold12pt7b : &FreeSansBold18pt7b, &small}) {
    int16_t x1, y1;
    uint16_t width, height;
    g.setFont(font);
    g.getTextBounds(value, 0, 0, &x1, &y1, &width, &height);
    if (x1 + width <= room) {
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
    if (x1 + width <= room) {
      text(g, small, x, y, shortName);
      return;
    }
  }
}

void dates(const Wsl::Stop &stop, char *out, size_t size, const char *dash = " - ") {
  char first[12], last[12];
  Sport::dateLabel(stop.firstDay, first, sizeof(first));
  Sport::dateLabel(stop.lastDay, last, sizeof(last));
  if (stop.firstDay == stop.lastDay) snprintf(out, size, "%s", first);
  else if (!strncmp(first, last, 3)) snprintf(out, size, "%s%s%s", first, dash, last + 4);
  else snprintf(out, size, "%s%s%s", first, dash, last);
}

const char *breakIcon(Adafruit_GFX &g, int x, int y, Wsl::BreakType kind) {
  g.drawCircle(x + 16, y + 16, 16, 0);
  switch (kind) {
    case Wsl::BreakType::Reef:
      g.drawCircleHelper(x + 16, y + 16, 8, 1 | 2, 0);
      g.drawFastHLine(x + 7, y + 17, 18, 0);
      for (int i = 0; i < 3; ++i) g.fillRect(x + 8 + 6 * i, y + 21, 4, 2, 0);
      return "REEF";
    case Wsl::BreakType::Point:
      g.fillTriangle(x + 6, y + 22, x + 14, y + 10, x + 26, y + 22, 0);
      g.drawFastHLine(x + 18, y + 19, 6, 1);
      return "POINT";
    case Wsl::BreakType::Beach:
      g.drawLine(x + 7, y + 22, x + 25, y + 11, 0);
      for (int i = 0; i < 3; ++i) g.drawFastHLine(x + 14 + 3 * i, y + 23 - 3 * i, 5, 0);
      return "BEACH";
    case Wsl::BreakType::Pool:
      g.drawRoundRect(x + 6, y + 10, 21, 13, 3, 0);
      g.drawLine(x + 10, y + 18, x + 14, y + 14, 0);
      g.drawLine(x + 14, y + 14, x + 18, y + 18, 0);
      g.drawLine(x + 18, y + 18, x + 22, y + 14, 0);
      return "POOL";
    case Wsl::BreakType::Unknown:
      break;
  }
  return "";
}

void upcomingStop(Adafruit_GFX &g, const Wsl::Stop &stop, Wsl::BreakType kind, int y) {
  constexpr int X = UPCOMING + 12, ROOM = CARD - 24, ICON_SPACE = 44;
  char date[24];
  if (kind == Wsl::BreakType::Unknown) {
    name(g, X, y, stop.name);
    dates(stop, date, sizeof(date));
    text(g, FreeSans12pt7b, X, y + 26, date);
    return;
  }

  const char *type = breakIcon(g, X, y - 14, kind);
  name(g, X + ICON_SPACE, y, stop.name, ROOM - ICON_SPACE);
  dates(stop, date, sizeof(date), "-");
  char detail[32];
  snprintf(detail, sizeof(detail), "%s / %s", date, type);
  g.setFont(&FreeSans9pt7b);
  int16_t x1, y1;
  uint16_t width, height;
  g.getTextBounds(detail, 0, 0, &x1, &y1, &width, &height);
  if (x1 + width <= ROOM - ICON_SPACE) {
    text(g, FreeSans9pt7b, X + ICON_SPACE, y + 21, detail);
  } else {
    text(g, FreeSans9pt7b, X + ICON_SPACE, y + 17, date);
    text(g, FreeSansBold9pt7b, X + ICON_SPACE, y + 34, type);
  }
}

void dayCounter(Adafruit_GFX &g, int x, int day, int total) {
  constexpr int ROOM = CARD - 24, BAR_Y = 259, BAR_H = 11;
  char label[20];
  snprintf(label, sizeof(label), "%02d", day);
  text(g, FreeSansBold24pt7b, x, 246, label);
  const int suffixX = g.getCursorX() + 8;
  snprintf(label, sizeof(label), "OF %d DAYS", total);
  text(g, total < 100 ? FreeSansBold12pt7b : FreeSansBold9pt7b, suffixX, 243, label);
  if (total > 21) {
    g.drawRect(x, BAR_Y, ROOM, BAR_H, 0);
    g.fillRect(x + 1, BAR_Y + 1, (ROOM - 2) * day / total, BAR_H - 2, 0);
    return;
  }
  for (int i = 0; i < total; i++) {
    const int left = x + i * ROOM / total;
    const int width = x + (i + 1) * ROOM / total - left - 3;
    if (i < day) g.fillRect(left, BAR_Y, width, BAR_H, 0);
    else g.drawRect(left, BAR_Y, width, BAR_H, 0);
  }
}

void calendarChip(Adafruit_GFX &g, int x, int remaining) {
  constexpr int Y = 346;
  g.drawRoundRect(x, Y, CARD - 24, 30, 4, 0);
  g.drawRect(x + 8, Y + 8, 17, 15, 0);
  g.drawFastHLine(x + 8, Y + 13, 17, 0);
  g.drawFastVLine(x + 12, Y + 5, 6, 0);
  g.drawFastVLine(x + 20, Y + 5, 6, 0);
  char label[24];
  if (remaining == 0) snprintf(label, sizeof(label), "LAST DAY");
  else snprintf(label, sizeof(label), "%d %s LEFT", remaining, remaining == 1 ? "DAY" : "DAYS");
  text(g, FreeSansBold9pt7b, x + 33, Y + 21, label);
}

void seasonNote(Adafruit_GFX &g, const Wsl::Report &report) {
  card(g, NOTE, "SEASON NOTE");
  const int x = NOTE + 12;
  char label[40];
  if (report.finalePoints) {
    const auto &finale = report.stops[report.count - 1];
    g.fillRect(x + 5, 203, 13, 7, 0);
    g.fillCircle(x + 11, 210, 6, 0);
    g.drawRoundRect(x, 205, 23, 9, 3, 0);
    g.fillRect(x + 10, 215, 3, 4, 0);
    g.fillRect(x + 5, 219, 13, 3, 0);
    text(g, FreeSansBold9pt7b, x + 31, 219, "TOUR FINALE");
    name(g, x, 252, finale.name);
    if (report.finalePoints >= 1000)
      snprintf(label, sizeof(label), "Up to %u,%03u pts",
               report.finalePoints / 1000U, report.finalePoints % 1000U);
    else
      snprintf(label, sizeof(label), "Up to %u pts", static_cast<unsigned>(report.finalePoints));
    text(g, FreeSans12pt7b, x, 276, label);
    dates(finale, label, sizeof(label));
    text(g, FreeSans12pt7b, x, 301, label);
  }
  if (report.counted) {
    if (report.finalePoints) g.drawFastHLine(x, 315, CARD - 24, 0);
    snprintf(label, sizeof(label), "Best %u of %u", report.counted, report.count);
    text(g, report.finalePoints ? FreeSansBold12pt7b : FreeSansBold18pt7b, x,
         report.finalePoints ? 343 : 234, label);
    text(g, FreeSans12pt7b, x, report.finalePoints ? 370 : 263, "results count");
  }
  if (!report.counted && !report.finalePoints)
    text(g, FreeSans12pt7b, x, 233, "Published dates only");
}

void seasonStrip(Adafruit_GFX &g, const Wsl::Report &report, Wsl::Position pos, int day) {
  constexpr int EDGE = RIGHT - 1, AXIS = 449, BAR_Y = 441, BAR_H = 15, MONTH_Y = 483;
  int32_t first = report.stops[0].firstDay, last = report.stops[0].lastDay;
  for (uint8_t i = 1; i < report.count; i++) {
    const auto &stop = report.stops[i];
    if (stop.firstDay < first) first = stop.firstDay;
    if (stop.lastDay > last) last = stop.lastDay;
  }
  int year, firstMonth, lastMonth, unused;
  Sport::civilFromDays(first, year, firstMonth, unused);
  Sport::civilFromDays(last, year, lastMonth, unused);
  const auto monthStart = [year](int month) {
    return month == 13 ? Sport::daysFromCivil(year + 1, 1, 1) :
                         Sport::daysFromCivil(year, month, 1);
  };
  const int32_t start = monthStart(firstMonth), end = monthStart(lastMonth + 1);
  const auto px = [&](int32_t date) {
    return LEFT + ((date - start) * (EDGE - LEFT) + (end - start) / 2) / (end - start);
  };

  text(g, FreeSansBold12pt7b, LEFT, 423, "SEASON / WAITING WINDOWS");
  if (pos.phase == Wsl::Phase::Unknown) {
    text(g, FreeSansBold9pt7b, 624, 422, "CLOCK NOT SET");
  } else {
    g.drawRect(461, 409, 16, 12, 0);
    g.drawFastHLine(463, 413, 12, 0);
    g.drawFastHLine(463, 417, 12, 0);
    text(g, FreeSansBold9pt7b, 481, 422, "CLOSED");
    g.fillRect(561, 409, 16, 12, 0);
    text(g, FreeSansBold9pt7b, 581, 422, "OPEN");
    g.drawRect(644, 409, 16, 12, 0);
    text(g, FreeSansBold9pt7b, 664, 422, "UPCOMING");
  }
  g.drawFastHLine(LEFT, AXIS, RIGHT - LEFT, 0);
  g.drawFastVLine(EDGE, AXIS - 9, 19, 0);
  static constexpr char MONTHS[] = "JANFEBMARAPRMAYJUNJULAUGSEPOCTNOVDEC";
  for (int month = firstMonth; month <= lastMonth; month++) {
    const int x = px(monthStart(month));
    const int center = (x + px(monthStart(month + 1))) / 2;
    g.drawFastVLine(x, AXIS - 9, 19, 0);
    char label[4];
    snprintf(label, sizeof(label), "%.3s", MONTHS + (month - 1) * 3);
    text(g, FreeSansBold9pt7b, center - 17, MONTH_Y, label);
  }

  int gap = 0, gapLeft = 0, gapRight = 0;
  for (uint8_t i = 0; i < report.count; i++) {
    const auto &stop = report.stops[i];
    const int left = px(stop.firstDay), right = px(stop.lastDay + 1);
    if (i != 0) {
      const int32_t prevEnd = report.stops[i - 1].lastDay + 1;
      const int days = stop.firstDay - prevEnd;
      if (days > gap) {
        gap = days;
        gapLeft = px(prevEnd);
        gapRight = left;
      }
    }
    const bool open = i == pos.index && pos.phase == Wsl::Phase::Open;
    g.fillRect(left, BAR_Y, right - left, BAR_H, open ? 0 : 1);
    if (!open) g.drawRect(left, BAR_Y, right - left, BAR_H, 0);
    if (i < pos.index && right - left > 3) {
      for (int y = BAR_Y + 4; y < BAR_Y + BAR_H - 1; y += 4)
        g.drawFastHLine(left + 1, y, right - left - 2, 0);
    }
    if (open && day > 0) {
      const int x = (px(stop.firstDay + day - 1) + px(stop.firstDay + day)) / 2;
      g.fillTriangle(x - 4, BAR_Y - 9, x + 4, BAR_Y - 9, x, BAR_Y - 3, 0);
    }
  }
  if (gapRight - gapLeft >= 100) {
    char label[16];
    snprintf(label, sizeof(label), "%d-DAY GAP", gap);
    int16_t x1, y1;
    uint16_t width, height;
    g.setFont(&FreeSansBold9pt7b);
    g.getTextBounds(label, 0, 0, &x1, &y1, &width, &height);
    if (width <= gapRight - gapLeft + 20)
      text(g, FreeSansBold9pt7b, (gapLeft + gapRight - width) / 2 - x1, BAR_Y - 4, label);
  }
  if (report.finalePoints) {
    const auto &finale = report.stops[report.count - 1];
    const int x = (px(finale.firstDay) + px(finale.lastDay + 1)) / 2;
    constexpr int Y = BAR_Y + BAR_H;
    g.drawFastVLine(x, Y, 13, 0);
    g.fillRect(x + 1, Y + 2, 9, 6, 0);
    g.fillTriangle(x + 9, Y + 2, x + 14, Y + 4, x + 9, Y + 7, 0);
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
  const int day = open ? Wsl::windowDay(stop, now) : 0;
  text(g, FreeSansBold24pt7b, LEFT, 106, ended ? "Season complete" : stop.name);
  char label[80];
  snprintf(label, sizeof(label), "%u MEN'S CHAMPIONSHIP TOUR  /  STOP %02u OF %02u", report.year,
           ended ? report.count : pos.index + 1, report.count);
  text(g, FreeSansBold12pt7b, LEFT, 136, label);

  card(g, LEFT, ended ? "FINAL WINDOW" : open ? "WINDOW OPEN" :
       pos.phase == Wsl::Phase::Unknown ? "FIRST WINDOW" : "NEXT WINDOW");
  const int x = LEFT + 12;
  if (day) dayCounter(g, x, day, Wsl::windowDays(stop));
  dates(stop, label, sizeof(label));
  text(g, FreeSansBold12pt7b, x, day ? 302 : 250, label);
  text(g, FreeSans12pt7b, x, day ? 333 : 284, stop.place);
  if (day) calendarChip(g, x, Wsl::windowDays(stop) - day);
  else text(g, FreeSans12pt7b, x, 365, ended ? "Dates concluded" :
            open ? "Not a live status" : "Not a heat start");

  card(g, UPCOMING, "COMING UP");
  if (static_cast<unsigned>(pos.index) + 1 >= report.count)
    text(g, FreeSans12pt7b, UPCOMING + 12, 233, "No later stops");
  for (unsigned i = pos.index + 1, row = 0; i < report.count && row < 3; i++, row++) {
    const int y = 219 + row * 62;
    upcomingStop(g, report.stops[i], report.breakType(i), y);
    if (row < 2 && i + 1 < report.count) g.drawFastHLine(UPCOMING + 12, y + 37, CARD - 24, 0);
  }

  seasonNote(g, report);

  seasonStrip(g, report, pos, day);
  g.drawFastHLine(LEFT, 492, RIGHT - LEFT, 0);
  text(g, FreeSans12pt7b, LEFT, 518, "Venue-local dates  /  Calendar only, not heat status");
  const bool old = now > 0 && Sport::stale(now, report.fetchedAt, report.generated,
      Schedule::staleAfter(Schedule::Feed::Wsl, report.fetchedAt, DeviceProfile::ZONE));
  if (old || problem != Sport::Problem::None)
    text(g, FreeSansBold12pt7b, 624, 518, old ? "OLD DATA" : "CACHED");
}
}  // namespace WslView
