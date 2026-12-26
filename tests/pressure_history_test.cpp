#include <cassert>
#include <cstring>
#include "../src/data_parse.h"
#include "../src/pressure_history.h"

using namespace Pressure;

static int64_t at(const char *time) { return DataParse::minuteOf(time); }

static bool flat(const History &h, float value) {
  for (float v : h.hPa)
    if (v != value) return false;
  return true;
}

int main() {
  History h;
  memset(&h, 0xA5, sizeof(h));  // Uninitialized RTC memory.
  record(h, at("2026-12-25T13:30"), 1015);
  assert(h.valid == 1 && flat(h, 1015) && h.lastHour == at("2026-12-25T13:00") / 60);
  // After a restart only the current hour is measured; the rest is seeded.
  assert(h.measured == 1 && measured(h, HOURS - 1) && !measured(h, HOURS - 2));

  // Readings within the same hour replace the newest value only.
  record(h, at("2026-12-25T13:45"), 1016);
  assert(h.hPa[HOURS - 1] == 1016 && h.hPa[HOURS - 2] == 1015);
  assert(h.measured == 1);

  // Each new hour drops the oldest value.
  record(h, at("2026-12-25T14:00"), 1017);
  assert(h.hPa[HOURS - 1] == 1017 && h.hPa[HOURS - 2] == 1016 && h.hPa[HOURS - 3] == 1015);
  assert(h.hPa[0] == 1015);
  assert(h.measured == 2 && measured(h, HOURS - 2) && !measured(h, HOURS - 3));

  // Missed hours are interpolated toward the new reading.
  record(h, at("2026-12-25T17:10"), 1011);
  assert(h.hPa[HOURS - 1] == 1011 && h.hPa[HOURS - 2] == 1013 &&
         h.hPa[HOURS - 3] == 1015 && h.hPa[HOURS - 4] == 1017);
  assert(h.measured == 5);

  // A repeated hour when DST ends keeps the history.
  record(h, at("2026-12-25T16:20"), 1010);
  assert(h.hPa[HOURS - 1] == 1010 && h.hPa[HOURS - 2] == 1013);

  // 23 hours later the first readings have almost scrolled out.
  record(h, at("2026-12-26T16:00"), 1012);
  assert(h.hPa[0] == 1010 && h.hPa[HOURS - 1] == 1012);
  assert(h.measured == HOURS && measured(h, 0));

  // Implausible or untimed readings are ignored.
  record(h, at("2026-12-26T17:00"), 500);
  record(h, -1, 1012);
  assert(h.hPa[HOURS - 1] == 1012 && h.lastHour == at("2026-12-26T16:00") / 60);

  // A day-long gap or the clock moving well backwards restarts as a flat line.
  record(h, at("2026-12-27T16:00"), 1020);
  assert(flat(h, 1020) && h.measured == 1);
  record(h, at("2026-12-27T10:00"), 1019);
  assert(flat(h, 1019));

  // A history without a usable measured count restarts as a flat line.
  h.measured = 0;
  record(h, at("2026-12-27T11:00"), 1018);
  assert(flat(h, 1018) && h.measured == 1);

  // Three-hour tendency needs four measured hours; small changes are steady.
  assert(tendency(h) == Tendency::Unknown);
  record(h, at("2026-12-27T12:00"), 1017);
  record(h, at("2026-12-27T13:00"), 1016);
  assert(tendency(h) == Tendency::Unknown);
  record(h, at("2026-12-27T14:00"), 1016.6f);
  assert(tendency(h) == Tendency::Falling);  // 1018 -> 1016.6
  record(h, at("2026-12-27T15:00"), 1017.4f);
  assert(tendency(h) == Tendency::Steady);   // 1017 -> 1017.4
  record(h, at("2026-12-27T16:00"), 1017);
  record(h, at("2026-12-27T17:00"), 1018);
  assert(tendency(h) == Tendency::Rising);   // 1016.6 -> 1018

  float low = 1014, high = 1016;
  range(low, high);
  assert(low == 1010 && high == 1020);
  low = 1000;
  high = 1020;
  range(low, high);
  assert(low == 1000 && high == 1020);
  return 0;
}
