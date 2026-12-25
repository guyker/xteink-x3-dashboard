#include <cassert>
#include <cstring>
#include "../src/retained_dashboard.h"

int main() {
  Retained::Snapshot snapshot = {};
  assert(!Retained::valid(snapshot));
  snapshot.data.weather.temperature = 23.5f;
  snapshot.data.weather.available = 1;
  strcpy(snapshot.data.hourly.hours[0].time, "2026-12-24T15:00");
  snapshot.data.weather.days[0].sun = {1065560000, 1065560600, 27, 85};
  snapshot.data.hourly.hours[0].gust = 51;
  snapshot.data.hourly.hours[0].dust = 151;
  snapshot.data.events.dateCount = 1;
  strcpy(snapshot.data.events.dates[0].date, "2026-12-24");
  strcpy(snapshot.data.events.dates[0].text, "date");
  snapshot.checksum = Retained::checksum(snapshot.data);
  snapshot.magic = Retained::MAGIC;
  assert(Retained::valid(snapshot));
  snapshot.data.hourly.hours[0].dust = 0;
  assert(!Retained::valid(snapshot));
  snapshot.data.hourly.hours[0].dust = 151;
  snapshot.data.weather.days[0].sun.civil++;
  assert(!Retained::valid(snapshot));
  snapshot.data.weather.days[0].sun.civil--;
  assert(Retained::valid(snapshot));
  snapshot.data.events.dates[0].text[0] = 'D';
  assert(!Retained::valid(snapshot));
  snapshot.data.events.dates[0].text[0] = 'd';
  assert(Retained::valid(snapshot));
  Pressure::record(snapshot.data.pressure, 1065560000, 1013.2f);
  assert(!Retained::valid(snapshot));
  snapshot.checksum = Retained::checksum(snapshot.data);
  assert(Retained::valid(snapshot));
  snapshot.data.weather.temperature = 24;
  assert(!Retained::valid(snapshot));
  snapshot.checksum = Retained::checksum(snapshot.data);
  snapshot.magic = 0;
  assert(!Retained::valid(snapshot));
}