#include <cassert>
#include "../src/diary.h"
#include "../src/retained_value.h"

int main() {
  Diary::Day day;
  day.date = 20820;
  Diary::record(day, true, false, false, 10, 81, false, {7, 5, -64, true, true});
  Diary::record(day, false, true, false, 3, -1, true, {});
  assert(day.wakes == 2 && day.timer == 1 && day.power == 1 && day.awakeSeconds == 13);
  assert(day.feedsOk == 2 && day.feedsFailed == 1 && day.failedFeeds == 2);
  assert(day.wifiOk == 1 && day.rssi == -64 && day.battery == 81 && day.charged);
  assert(Diary::slot(day.date) == Diary::slot(day.date + 30));
  RetainedValue::Snapshot<Diary::Day> saved;
  RetainedValue::save(saved, day);
  assert(RetainedValue::restore(saved, day) && Diary::valid(day));
  saved.value.awakeSeconds++;
  assert(!RetainedValue::restore(saved, day));
}
