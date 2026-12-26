#include <cassert>
#include "../src/data_parse.h"
#include "../src/pressure_history.h"

using namespace Pressure;

static int64_t at(const char *time) { return DataParse::minuteOf(time); }

int main() {
  History h = {};
  assert(!measured(h, HOURS - 1) && !hasLine(h));
  record(h, at("2026-12-25T13:30"), 1015);
  assert(measured(h, HOURS - 1) && !hasLine(h));
  for (uint8_t i = 0; i < HOURS - 1; i++) assert(!measured(h, i));

  // Readings within the same hour replace the newest value only.
  record(h, at("2026-12-25T13:45"), 1016);
  assert(h.hPa[HOURS - 1] == 1016 && !hasLine(h));

  // Two consecutive readings create just one segment.
  record(h, at("2026-12-25T14:00"), 1017);
  assert(h.hPa[HOURS - 1] == 1017 && h.hPa[HOURS - 2] == 1016);
  assert(hasLine(h) && hasSegment(h, HOURS - 1) && !hasSegment(h, HOURS - 2));

  // Missed hours leave a gap without erasing an older segment.
  record(h, at("2026-12-25T17:10"), 1011);
  assert(!measured(h, HOURS - 2) && !measured(h, HOURS - 3));
  assert(h.hPa[HOURS - 1] == 1011 && h.hPa[HOURS - 4] == 1017 && h.hPa[HOURS - 5] == 1016);
  assert(hasLine(h) && hasSegment(h, HOURS - 4) && !hasSegment(h, HOURS - 3) &&
         !hasSegment(h, HOURS - 2) && !hasSegment(h, HOURS - 1));
  assert(tendency(h) == Tendency::Unknown);

  // A repeated hour when DST ends keeps the history.
  record(h, at("2026-12-25T16:20"), 1010);
  assert(h.hPa[HOURS - 1] == 1010 && !measured(h, HOURS - 2));

  // A 23-hour gap keeps the previous reading at the far left but draws no line.
  record(h, at("2026-12-26T16:00"), 1012);
  assert(h.hPa[0] == 1010 && h.hPa[HOURS - 1] == 1012);
  assert(!hasLine(h));

  // Implausible or untimed readings are ignored.
  record(h, at("2026-12-26T17:00"), 500);
  record(h, -1, 1012);
  assert(h.hPa[HOURS - 1] == 1012 && h.lastHour == at("2026-12-26T16:00") / 60);

  // A day-long gap or the clock moving well backwards leaves only a new reading.
  record(h, at("2026-12-27T16:00"), 1020);
  assert(h.hPa[HOURS - 1] == 1020 && !measured(h, 0) && !hasLine(h));
  record(h, at("2026-12-27T10:00"), 1019);
  assert(h.hPa[HOURS - 1] == 1019 && h.lastHour == at("2026-12-27T10:00") / 60 && !hasLine(h));

  // Three-hour tendency needs four consecutive readings; small changes are steady.
  assert(tendency(h) == Tendency::Unknown);
  record(h, at("2026-12-27T11:00"), 1018);
  record(h, at("2026-12-27T12:00"), 1017);
  assert(tendency(h) == Tendency::Unknown);
  record(h, at("2026-12-27T13:00"), 1016);
  assert(tendency(h) == Tendency::Falling);  // 1019 -> 1016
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
