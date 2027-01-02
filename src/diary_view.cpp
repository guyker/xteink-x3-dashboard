// The device-local 30-day diary and battery chart.
#include "diary_view.h"
#include "draw_common.h"
#include "fonts.h"
#include "views.h"

namespace DiaryView {
static void label(int x, int y, const GFXfont &font, const char *text) {
  canvas.setFont(&font);
  canvas.setTextColor(0);
  canvas.setCursor(x, y);
  canvas.print(text);
}

void draw(const Diary::Day &today, const Diary::Day *history) {
  char line[96];
  label(32, 100, FreeSansBold24pt7b, "My last 30 days");
  if (!today.date) {
    label(32, 163, FreeSans18pt7b, "I'm waiting for the clock to sync.");
    return;
  }
  uint32_t wakes = 0, failures = 0, opens[Diary::VIEWS] = {};
  unsigned observed = 0, active = 0, streak = 0;
  int previousX = -1, previousY = 0;
  int firstBattery = -1, firstAge = -1, lastBattery = -1;
  canvas.drawFastHLine(54, 429, 691, 0);
  canvas.drawFastHLine(54, 317, 691, 0);
  for (unsigned age = Diary::DAYS; age-- > 0;) {
    const auto date = today.date - age;
    const auto &day = age ? history[Diary::slot(date)] : today;
    if (day.date != date || !day.wakes) {
      previousX = -1;
      firstBattery = lastBattery = -1;
      streak = 0;
      continue;
    }
    ++observed;
    wakes += day.wakes;
    failures += day.feedsFailed;
    for (unsigned i = 0; i < Diary::VIEWS; ++i) opens[i] += day.opens[i];
    if (day.power) { ++active; ++streak; }
    else streak = 0;
    if (day.battery < 0) {
      previousX = -1;
      firstBattery = lastBattery = -1;
      continue;
    }
    if (day.charged || day.battery > lastBattery || firstBattery < 0) {
      firstBattery = day.battery;
      firstAge = age;
    }
    lastBattery = day.battery;
    const int x = 61 + (Diary::DAYS - 1 - age) * 23;
    const int y = 426 - day.battery * 106 / 100;
    if (previousX >= 0) canvas.drawLine(previousX, previousY, x, y, 0);
    canvas.fillCircle(x, y, 3, 0);
    previousX = x;
    previousY = y;
  }
  snprintf(line, sizeof(line), "I woke %lu times across %u recorded days.",
           static_cast<unsigned long>(wakes), observed);
  label(32, 149, FreeSans18pt7b, line);
  snprintf(line, sizeof(line), "%u days with Power wakes  /  %u in a row",
           active, streak);
  label(32, 185, FreeSans12pt7b, line);
  unsigned favorite = 0;
  for (unsigned i = 1; i < Diary::VIEWS; ++i) if (opens[i] > opens[favorite]) favorite = i;
  if (opens[favorite])
    snprintf(line, sizeof(line), "Most opened: %s  /  %lu feed failures",
             viewName(static_cast<Navigation::View>(favorite)),
             static_cast<unsigned long>(failures));
  else
    snprintf(line, sizeof(line), "%lu feed failures  /  No view changes recorded",
             static_cast<unsigned long>(failures));
  label(32, 216, FreeSans12pt7b, line);
  label(32, 264, FreeSansBold18pt7b, "Battery");
  if (today.battery >= 0) snprintf(line, sizeof(line), "%d%% latest reading", today.battery);
  else snprintf(line, sizeof(line), "Reading unavailable");
  label(155, 264, FreeSans12pt7b, line);
  if (lastBattery >= 0 && firstAge >= 3 && firstBattery - lastBattery >= 5) {
    snprintf(line, sizeof(line), "Est. %d days at recent drain",
             lastBattery * firstAge / (firstBattery - lastBattery));
    label(490, 264, FreeSans12pt7b, line);
  }
  label(32, 301, FreeSans9pt7b, "100%");
  label(32, 452, FreeSans9pt7b, "29 days ago");
  label(688, 452, FreeSans9pt7b, "Today");
  snprintf(line, sizeof(line), "Today: %u wakes  /  %lu s awake  /  Wi-Fi %u OK, %u failed",
           today.wakes, static_cast<unsigned long>(today.awakeSeconds),
           today.wifiOk, today.wifiFailed);
  label(32, 498, FreeSans12pt7b, line);
}
}
