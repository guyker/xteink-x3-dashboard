// The WSL window or tour break, next stops, venue guide or alert and progress strip.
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
  g.drawCircle(x + 24, y + 24, 24, 0);
  switch (kind) {
    case Wsl::BreakType::Reef:
      g.drawCircleHelper(x + 24, y + 24, 12, 1 | 2, 0);
      g.drawCircleHelper(x + 24, y + 24, 11, 1 | 2, 0);
      g.fillRect(x + 11, y + 25, 27, 2, 0);
      for (int i = 0; i < 3; ++i) g.fillRect(x + 12 + 9 * i, y + 31, 6, 3, 0);
      return "REEF";
    case Wsl::BreakType::Point:
      g.fillTriangle(x + 9, y + 33, x + 21, y + 15, x + 39, y + 33, 0);
      g.fillRect(x + 27, y + 28, 9, 2, 1);
      return "POINT";
    case Wsl::BreakType::Beach:
      g.drawLine(x + 11, y + 33, x + 38, y + 17, 0);
      g.drawLine(x + 11, y + 34, x + 38, y + 18, 0);
      for (int i = 0; i < 3; ++i) g.fillRect(x + 21 + 5 * i, y + 35 - 5 * i, 7, 2, 0);
      return "BEACH";
    case Wsl::BreakType::Pool:
      g.drawRoundRect(x + 9, y + 15, 31, 20, 4, 0);
      g.drawRoundRect(x + 10, y + 16, 29, 18, 3, 0);
      g.drawLine(x + 15, y + 27, x + 21, y + 21, 0);
      g.drawLine(x + 21, y + 21, x + 27, y + 27, 0);
      g.drawLine(x + 27, y + 27, x + 33, y + 21, 0);
      return "POOL";
    case Wsl::BreakType::Unknown:
      break;
  }
  return "";
}

void upcomingStop(Adafruit_GFX &g, const Wsl::Stop &stop, Wsl::BreakType kind, int y) {
  constexpr int X = UPCOMING + 12, ROOM = CARD - 24, ICON_SPACE = 60;
  char date[24];
  name(g, X, y, stop.name);
  if (kind == Wsl::BreakType::Unknown) {
    dates(stop, date, sizeof(date));
    text(g, FreeSans12pt7b, X, y + 26, date);
    return;
  }

  const char *type = breakIcon(g, X, y + 12, kind);
  dates(stop, date, sizeof(date), "-");
  g.setFont(&FreeSans12pt7b);
  int16_t x1, y1;
  uint16_t width, height;
  g.getTextBounds(date, 0, 0, &x1, &y1, &width, &height);
  if (x1 + width <= ROOM - ICON_SPACE) {
    text(g, FreeSans12pt7b, X + ICON_SPACE, y + 26, date);
    text(g, FreeSansBold12pt7b, X + ICON_SPACE, y + 62, type);
  } else {
    char first[12], last[12];
    Sport::dateLabel(stop.firstDay, first, sizeof(first));
    Sport::dateLabel(stop.lastDay, last, sizeof(last));
    snprintf(date, sizeof(date), "%s -", first);
    text(g, FreeSans12pt7b, X + ICON_SPACE, y + 24, date);
    text(g, FreeSans12pt7b, X + ICON_SPACE, y + 44, last);
    text(g, FreeSansBold12pt7b, X + ICON_SPACE, y + 66, type);
  }
}

void progressBoxes(Adafruit_GFX &g, int x, int y, int filled, int total) {
  constexpr int ROOM = CARD - 24, HEIGHT = 11;
  if (total > 21) {
    g.drawRect(x, y, ROOM, HEIGHT, 0);
    g.fillRect(x + 1, y + 1, (ROOM - 2) * filled / total, HEIGHT - 2, 0);
    return;
  }
  for (int i = 0; i < total; i++) {
    const int left = x + i * ROOM / total;
    const int width = x + (i + 1) * ROOM / total - left - 3;
    if (i < filled) g.fillRect(left, y, width, HEIGHT, 0);
    else g.drawRect(left, y, width, HEIGHT, 0);
  }
}

// A large number with a bold suffix, as in "05 OF 12 DAYS".
void bigCount(Adafruit_GFX &g, int x, int value, const char *suffix) {
  char label[20];
  snprintf(label, sizeof(label), "%02d", value);
  text(g, FreeSansBold24pt7b, x, 246, label);
  const int suffixX = g.getCursorX() + 8;
  int16_t x1, y1;
  uint16_t width, height;
  g.setFont(&FreeSansBold12pt7b);
  g.getTextBounds(suffix, 0, 0, &x1, &y1, &width, &height);
  text(g, suffixX + x1 + width <= x + CARD - 24 ? FreeSansBold12pt7b : FreeSansBold9pt7b,
       suffixX, 243, suffix);
}

void dayCounter(Adafruit_GFX &g, int x, int day, int total) {
  char suffix[16];
  snprintf(suffix, sizeof(suffix), "OF %d DAYS", total);
  bigCount(g, x, day, suffix);
  progressBoxes(g, x, 259, day, total);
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

// Greedy word wrap; the last allowed line ends with "..." when text remains.
void wrap(Adafruit_GFX &g, const GFXfont &font, int x, int y, int step, int lines,
          const char *value, int room = CARD - 24) {
  g.setFont(&font);
  const auto fits = [&](const char *line) {
    int16_t x1, y1;
    uint16_t width, height;
    g.getTextBounds(line, 0, 0, &x1, &y1, &width, &height);
    return x1 + width <= room;
  };
  char line[Wsl::NOTE + 3];
  const char *at = value;
  for (int row = 0; row < lines && *at; row++) {
    while (*at == ' ') at++;
    size_t best = 0;
    for (size_t n = 1; at[n - 1]; n++) {
      if (at[n] != ' ' && at[n] != '\0') continue;
      snprintf(line, sizeof(line), "%.*s", static_cast<int>(n), at);
      if (!fits(line)) break;
      best = n;
    }
    if (!best) best = strcspn(at, " ");
    if (row == lines - 1 && at[best]) {
      while (best > 0) {
        snprintf(line, sizeof(line), "%.*s...", static_cast<int>(best), at);
        if (fits(line)) break;
        best--;
      }
    } else {
      snprintf(line, sizeof(line), "%.*s", static_cast<int>(best), at);
    }
    text(g, font, x, y + row * step, line);
    at += best;
  }
}

void seasonGlance(Adafruit_GFX &g, const Wsl::Report &report, int x) {
  char label[24];
  snprintf(label, sizeof(label), "%u STOPS", report.count);
  text(g, FreeSansBold18pt7b, x, 224, label);
  if (report.countries) {
    snprintf(label, sizeof(label), "in %u countries", report.countries);
    text(g, FreeSans12pt7b, x, 250, label);
  }
  uint8_t counts[5] = {};
  for (uint8_t i = 0; i < report.count; i++) counts[static_cast<uint8_t>(report.breakType(i))]++;
  for (int kind = 1, cell = 0; kind <= 4; kind++) {
    if (!counts[kind]) continue;
    const int cx = x + (cell % 2) * 110, cy = 260 + (cell / 2) * 52;
    const char *type = breakIcon(g, cx, cy, static_cast<Wsl::BreakType>(kind));
    snprintf(label, sizeof(label), "%u", counts[kind]);
    text(g, FreeSansBold12pt7b, cx + 53, cy + 22, label);
    text(g, FreeSansBold9pt7b, cx + 53, cy + 42, type);
    cell++;
  }
  if (const int gap = Wsl::longestGap(report)) {
    snprintf(label, sizeof(label), "%d", gap);
    text(g, FreeSansBold9pt7b, x, 382, "LONGEST GAP");
    text(g, FreeSansBold12pt7b, g.getCursorX() + 6, 382, label);
    text(g, FreeSansBold9pt7b, g.getCursorX() + 4, 382, gap == 1 ? "DAY" : "DAYS");
  }
}

void tourBreak(Adafruit_GFX &g, const Wsl::Report &report, Wsl::Position pos, int64_t now,
               int x) {
  const int days = Wsl::daysUntil(report.stops[pos.index], now);
  bigCount(g, x, days, days == 1 ? "DAY TO GO" : "DAYS TO GO");
  progressBoxes(g, x, 259, pos.index, report.count);
  char label[32];
  snprintf(label, sizeof(label), "%u of %u stops done", pos.index, report.count);
  text(g, FreeSansBold12pt7b, x, 300, label);
  g.drawFastHLine(x, 314, CARD - 24, 0);
  text(g, FreeSansBold9pt7b, x, 338, "LAST STOP");
  name(g, x, 368, report.stops[pos.index - 1].name);
}

void warningIcon(Adafruit_GFX &g, int x, int y) {
  g.fillTriangle(x + 17, y, x, y + 30, x + 34, y + 30, 0);
  g.fillRect(x + 15, y + 9, 5, 12, 1);
  g.fillRect(x + 15, y + 24, 5, 4, 1);
}

void tourAlert(Adafruit_GFX &g, const Wsl::Report &report) {
  card(g, NOTE, "TOUR ALERT");
  const int x = NOTE + 12;
  warningIcon(g, x, 199);
  char until[12], label[24];
  Sport::dateLabel(Sport::localDay(report.alertExpires - 1, 0), until, sizeof(until));
  snprintf(label, sizeof(label), "UNTIL %s", until);
  text(g, FreeSansBold9pt7b, x + 44, 212, "VERIFIED");
  text(g, FreeSansBold9pt7b, x + 44, 230, label);
  wrap(g, FreeSansBold12pt7b, x, 266, 24, 2, report.alertTitle);
  wrap(g, FreeSans12pt7b, x, 318, 24, 3, report.alertText);
}

void venueGuide(Adafruit_GFX &g, const Wsl::Report &report, Wsl::Position pos) {
  card(g, NOTE, "VENUE GUIDE");
  const int x = NOTE + 12;
  if (pos.phase == Wsl::Phase::Ended) {
    wrap(g, FreeSans12pt7b, x, 233, 24, 2, "Awaiting the next season's calendar");
    return;
  }
  const bool guide = report.guideStop &&
      (pos.phase == Wsl::Phase::Unknown || report.guideStop == pos.index + 1);
  const unsigned index = guide ? report.guideStop - 1U : pos.index;
  const auto kind = report.breakType(index);
  const int room = kind == Wsl::BreakType::Unknown ? CARD - 24 : CARD - 84;
  if (kind != Wsl::BreakType::Unknown) breakIcon(g, NOTE + CARD - 60, 197, kind);
  name(g, x, 224, report.stops[index].name, room);
  if (!guide) {
    text(g, FreeSans12pt7b, x, 252, "Guide not loaded");
    return;
  }
  text(g, FreeSans12pt7b, x, 250, report.guidePlace);
  g.drawFastHLine(x, 260, CARD - 24, 0);
  if (report.guideWave[0]) text(g, FreeSansBold12pt7b, x, 286, report.guideWave);
  wrap(g, FreeSans12pt7b, x, report.guideWave[0] ? 312 : 286, 24, report.guideWave[0] ? 3 : 4,
       report.guideNote);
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
  const bool between = pos.phase == Wsl::Phase::Upcoming && pos.index > 0;
  const auto &stop = report.stops[ended ? report.count - 1 : pos.index];
  const int day = open ? Wsl::windowDay(stop, now) : 0;
  text(g, FreeSansBold24pt7b, LEFT, 106, ended ? "Season complete" : open ? stop.name :
       between ? "Tour break" : pos.phase == Wsl::Phase::Upcoming ? "Off-season" :
       "Championship Tour");
  char label[80];
  if (open || ended)
    snprintf(label, sizeof(label), "%u MEN'S CHAMPIONSHIP TOUR  /  STOP %02u OF %02u",
             report.year, ended ? report.count : pos.index + 1, report.count);
  else if (pos.phase == Wsl::Phase::Unknown)
    snprintf(label, sizeof(label), "%u MEN'S CHAMPIONSHIP TOUR  /  %02u STOPS", report.year,
             report.count);
  else
    snprintf(label, sizeof(label), "%u MEN'S CHAMPIONSHIP TOUR  /  NEXT STOP %02u OF %02u",
             report.year, pos.index + 1, report.count);
  text(g, FreeSansBold12pt7b, LEFT, 136, label);

  const int x = LEFT + 12;
  if (between) {
    card(g, LEFT, "TOUR BREAK");
    tourBreak(g, report, pos, now, x);
  } else if (!open && !ended) {
    card(g, LEFT, "THIS SEASON");
    seasonGlance(g, report, x);
  } else {
    card(g, LEFT, ended ? "FINAL WINDOW" : "WINDOW OPEN");
    if (day) dayCounter(g, x, day, Wsl::windowDays(stop));
    dates(stop, label, sizeof(label));
    text(g, FreeSansBold12pt7b, x, day ? 302 : 250, label);
    if (report.guideStop == (ended ? report.count : pos.index + 1U))
      text(g, FreeSans12pt7b, x, day ? 333 : 284, report.guidePlace);
    if (day) calendarChip(g, x, Wsl::windowDays(stop) - day);
    else text(g, FreeSans12pt7b, x, 365, ended ? "Dates concluded" : "Not a live status");
  }

  card(g, UPCOMING, "COMING UP");
  const unsigned first = open ? pos.index + 1U : pos.index;
  if (first >= report.count)
    text(g, FreeSans12pt7b, UPCOMING + 12, 233, "No later stops");
  for (unsigned i = first, row = 0; i < report.count && row < 2; i++, row++) {
    const int y = 219 + row * 100;
    upcomingStop(g, report.stops[i], report.breakType(i), y);
    if (row == 0 && i + 1 < report.count) g.drawFastHLine(UPCOMING + 12, y + 70, CARD - 24, 0);
  }

  if (report.alertActive(now)) tourAlert(g, report);
  else venueGuide(g, report, pos);

  seasonStrip(g, report, pos, day);
  g.drawFastHLine(LEFT, 492, RIGHT - LEFT, 0);
  text(g, FreeSans12pt7b, LEFT, 518, "Venue-local dates  /  Calendar only, not heat status");
  const bool old = now > 0 && Sport::stale(now, report.fetchedAt, report.generated,
      Schedule::staleAfter(Schedule::Feed::Wsl, report.fetchedAt, DeviceProfile::ZONE));
  if (old || problem != Sport::Problem::None)
    text(g, FreeSansBold12pt7b, 624, 518, old ? "OLD DATA" : "CACHED");
}
}  // namespace WslView
