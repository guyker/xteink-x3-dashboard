#include <cassert>
#include <cstring>
#include "../src/retained_dashboard.h"

int main() {
  Retained::Snapshot snapshot = {};
  assert(!Retained::valid(snapshot));
  snapshot.data.weather.temperature = 23.5f;
  snapshot.data.weather.available = 1;
  snapshot.data.hourly.hours[0].time = Retained::encodeHourTime("2026-12-31T23:00");
  char time[17];
  assert(Retained::decodeHourTime(snapshot.data.hourly.hours[0].time, time));
  assert(strcmp(time, "2026-12-31T23:00") == 0);
  auto next = Retained::encodeHourTime("2027-01-01T00:00");
  assert(Retained::decodeHourTime(next, time) && strcmp(time, "2027-01-01T00:00") == 0);
  next.pairs[3] = 32;
  assert(!Retained::decodeHourTime(next, time));
  assert(Retained::decodeHourTime({}, time) && time[0] == '\0');
  snapshot.data.weather.days[0].sun = {1065560000, 1065560600, 27, 85};
  snapshot.data.hourly.hours[0].gust = 51;
  snapshot.data.hourly.hours[0].dust = 151;
  snapshot.data.hourly.hours[0].cape = 1100;
  snapshot.data.weather.uv = 7;
  snapshot.data.weather.gust = 54;
  snapshot.data.weather.pollen[0] = 207;
  snapshot.data.weather.aqiDetail = {13.1f, Insights::AqiPollutant::Pm25};
  snapshot.data.events.dateCount = 1;
  strcpy(snapshot.data.events.dates[0].date, "2026-12-24");
  strcpy(snapshot.data.events.dates[0].text, "date");
  snapshot.checksum = Retained::checksum(snapshot.data);
  snapshot.magic = Retained::MAGIC;
  assert(Retained::valid(snapshot));
  snapshot.data.weather.aqiDetail.pollutant = Insights::AqiPollutant::Pm10;
  assert(!Retained::valid(snapshot));
  snapshot.data.weather.aqiDetail.pollutant = Insights::AqiPollutant::Pm25;
  snapshot.data.weather.uv++;
  assert(!Retained::valid(snapshot));
  snapshot.data.weather.uv--;
  snapshot.data.hourly.hours[0].cape++;
  assert(!Retained::valid(snapshot));
  snapshot.data.hourly.hours[0].cape--;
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
  assert(Retained::valid(snapshot));

  // The outlook is retained so warnings and stretched tiles survive sleep.
  assert(Retained::outlookValid(snapshot.data.outdoor));
  snapshot.data.outdoor.status = OutdoorActivity::Status::Storm;
  snapshot.data.outdoor.temperatureTag = OutdoorActivity::TemperatureTag::Chilly;
  assert(!Retained::valid(snapshot));
  snapshot.checksum = Retained::checksum(snapshot.data);
  assert(Retained::valid(snapshot) && Retained::outlookValid(snapshot.data.outdoor));
  snapshot.data.outdoor.status = static_cast<OutdoorActivity::Status>(7);
  assert(!Retained::outlookValid(snapshot.data.outdoor));
  snapshot.data.outdoor.status = OutdoorActivity::Status::Go;
  snapshot.data.outdoor.temperatureTag = static_cast<OutdoorActivity::TemperatureTag>(7);
  assert(!Retained::outlookValid(snapshot.data.outdoor));

  snapshot.magic = 0;
  assert(!Retained::valid(snapshot));
}