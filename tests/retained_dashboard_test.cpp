#include <cassert>
#include <cstring>
#include <initializer_list>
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
  next.minute = 60;
  assert(!Retained::decodeHourTime(next, time));
  next = Retained::encodeHourTime("2000-02-29T23:59");
  assert(Retained::decodeHourTime(next, time) && strcmp(time, "2000-02-29T23:59") == 0);
  next.year = 1;
  assert(!Retained::decodeHourTime(next, time));
  assert(Retained::decodeHourTime({}, time) && time[0] == '\0');
  snapshot.data.weather.days[0].sun = {1065560000, 1065560600, 27, 85};
  snapshot.data.hourly.hours[0].gust = 51;
  snapshot.data.hourly.hours[0].dust = 151;
  snapshot.data.hourly.hours[0].cape = 1100;
  snapshot.data.weather.uv = 7;
  snapshot.data.weather.pressure = 1013.2f;
  snapshot.data.weather.gust = 54;
  snapshot.data.weather.pollen[0] = 207;
  snapshot.data.weather.aqiDetail = {13.1f, Insights::AqiPollutant::Pm25};
  Calendar::Events calendar = {};
  strcpy(calendar.fetchedFor, "2026-12-24");
  calendar.dateCount = 1;
  strcpy(calendar.dates[0].date, "2026-12-24");
  strcpy(calendar.dates[0].text, "date");
  snapshot.data.events = Retained::packEvents(calendar);
  snapshot.checksum = Retained::checksum(snapshot.data);
  snapshot.magic = Retained::MAGIC;
  assert(Retained::valid(snapshot));
  snapshot.data.weather.pressure += 1;
  assert(!Retained::valid(snapshot));
  snapshot.data.weather.pressure -= 1;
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
  snapshot.data.events.text[0] = 'D';
  assert(!Retained::valid(snapshot));
  snapshot.data.events.text[0] = 'd';
  assert(Retained::valid(snapshot));
  Pressure::History pressure = {};
  Pressure::record(pressure, 1065560000, 1013.2f);
  snapshot.data.pressure = Retained::packPressure(pressure);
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

  // Numbers at the API's precision come back unchanged; NAN stays NAN.
  const float tenths[] = {0, 0.1f, 18.9f, 21.6f, 36.7f, 185.3f, 440.5f, 1013.2f};
  for (float value : tenths)
    assert(Retained::unpackUnsigned(Retained::packUnsigned(value, 10), 10) == value);
  const float hundredths[] = {0, 0.01f, 2.95f, 3.65f, 3.9f, 12.34f};
  for (float value : hundredths)
    assert(Retained::unpackUnsigned(Retained::packUnsigned(value, 100), 100) == value);
  const float temperatures[] = {-12.4f, -0.1f, 0, 9, 45.3f};
  for (float value : temperatures)
    assert(Retained::unpackSigned(Retained::packSigned(value, 10), 10) == value);
  assert(isnan(Retained::unpackUnsigned(Retained::packUnsigned(NAN, 10), 10)));
  assert(isnan(Retained::unpackSigned(Retained::packSigned(NAN, 10), 10)));
  assert(Retained::packUnsigned(20000, 10) == Retained::MISSING - 1);

  char day[11];
  assert(Retained::decodeDayDate(Retained::encodeDayDate("2027-01-09"), day) &&
         !strcmp(day, "2027-01-09"));
  assert(Retained::decodeDayDate(Retained::encodeDayDate(""), day) && !day[0]);
  Retained::DayDate badDay = Retained::encodeDayDate("2027-01-09");
  badDay.pairs[2] = 13;
  assert(!Retained::decodeDayDate(badDay, day));

  const Pressure::History restored = Retained::unpackPressure(Retained::packPressure(pressure));
  assert(restored.lastHour == pressure.lastHour && restored.hPa[Pressure::HOURS - 1] == 1013.2f);
  assert(restored.hPa[0] == 0 && Pressure::hasLine(restored) == Pressure::hasLine(pressure));

  // Events keep their days, text, kind and icon; an empty calendar stays empty.
  Calendar::Events events = {};
  strcpy(events.fetchedFor, "2026-12-31");
  events.dateCount = 2;
  strcpy(events.dates[0].date, "2026-12-31");
  strcpy(events.dates[0].text, "first");
  strcpy(events.dates[1].date, "2027-01-02");
  strcpy(events.dates[1].text, "third");
  events.count = 2;
  events.items[0] = Calendar::Event{"2026-12-31", "Chanukah: 8 Candles", "hebrew",
                                    Calendar::Kind::Minor, Calendar::Icon::Menorah};
  events.items[1] = Calendar::Event{"2027-01-01", "Asara B'Tevet", "",
                                    Calendar::Kind::Fast, Calendar::Icon::None};
  Calendar::Events unpacked;
  assert(Retained::unpackEvents(Retained::packEvents(events), unpacked));
  assert(!memcmp(&unpacked, &events, sizeof(events)));
  assert(Retained::unpackEvents(Retained::packEvents(Calendar::Events{}), unpacked));
  assert(!unpacked.fetchedFor[0] && !unpacked.count && !unpacked.dateCount);

  // Text that doesn't fit drops the last events, never today's.
  Calendar::Events crowded = events;
  crowded.count = Calendar::MAX_EVENTS;
  for (uint8_t i = 0; i < Calendar::MAX_EVENTS; i++) {
    Calendar::Event &event = crowded.items[i];
    snprintf(event.date, sizeof(event.date), "%s", i < 4 ? "2026-12-31" : "2027-01-02");
    memset(event.title, 'a' + i, Calendar::TITLE - 1);
    event.title[Calendar::TITLE - 1] = '\0';
    event.hebrew[0] = '\0';
  }
  const Retained::Events packed = Retained::packEvents(crowded);
  assert(packed.count == 6 && packed.items[3].day == 0 && packed.items[5].day == 2);
  assert(Retained::unpackEvents(packed, unpacked) && unpacked.count == 6);
  assert(!strcmp(unpacked.items[5].title, crowded.items[5].title));

  // Corrupted packed events are rejected.
  Retained::Events broken = Retained::packEvents(events);
  broken.items[0].day = Calendar::DATE_DAYS;
  assert(!Retained::unpackEvents(broken, unpacked));
  broken = Retained::packEvents(events);
  broken.items[1].icon = static_cast<Calendar::Icon>(200);
  assert(!Retained::unpackEvents(broken, unpacked));
  broken = Retained::packEvents(events);
  memset(broken.text, 'x', sizeof(broken.text));
  assert(!Retained::unpackEvents(broken, unpacked));
  broken = Retained::packEvents(events);
  broken.count = Calendar::MAX_EVENTS + 1;
  assert(!Retained::unpackEvents(broken, unpacked));

  // A whole snapshot round-trips: values come back exact, missing ones as NAN.
  Retained::Snapshot full = {};
  const Retained::DayValues dayIn = {31.4f, -2.7f, 36000, 50400, 3, 40,
                                     1065560000, 1065600000, 27, 85};
  Retained::packDay(dayIn, full.data.weather.days[0]);
  Retained::packDay({NAN, NAN, NAN, NAN, 0, -1, 0, 0, 0, 0}, full.data.weather.days[1]);
  Retained::packDay({20, 10, 0, 0, 1, 0, INT64_MAX, 0, 0, 0}, full.data.weather.days[2]);
  const Retained::HourValues hourIn = {-3.2f, 18.9f, 35, 61, 42.5f, 151.3f, 2.95f, 7.25f, 88,
                                       1100.4f, 57, -6.8f, 93};
  Retained::packHour(hourIn, full.data.hourly.hours[0]);
  Retained::packHour({NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN, NAN},
                     full.data.hourly.hours[1]);
  full.data.pressure = Retained::packPressure(pressure);
  full.data.events = Retained::packEvents(events);
  full.checksum = Retained::checksum(full.data);
  full.magic = Retained::MAGIC;
  Retained::Snapshot copy;
  memcpy(&copy, &full, sizeof(full));
  assert(Retained::valid(copy));

  const Retained::DayValues dayOut = Retained::unpackDay(copy.data.weather.days[0]);
  assert(dayOut.high == dayIn.high && dayOut.low == dayIn.low);
  assert(dayOut.sunshine == dayIn.sunshine && dayOut.daylight == dayIn.daylight);
  assert(dayOut.code == dayIn.code && dayOut.rain == dayIn.rain);
  assert(dayOut.rise == dayIn.rise && dayOut.set == dayIn.set);
  assert(dayOut.civil == dayIn.civil && dayOut.twilight == dayIn.twilight);
  const Retained::DayValues missingDay = Retained::unpackDay(copy.data.weather.days[1]);
  assert(isnan(missingDay.high) && isnan(missingDay.low));
  assert(isnan(missingDay.sunshine) && isnan(missingDay.daylight) && missingDay.rain == -1);
  const Retained::DayValues farSun = Retained::unpackDay(copy.data.weather.days[2]);
  assert(farSun.rise == -1 && farSun.set == -1);

  const Retained::HourValues hourOut = Retained::unpackHour(copy.data.hourly.hours[0]);
  assert(!memcmp(&hourOut, &hourIn, sizeof(hourIn)));
  const Retained::HourValues missingHour = Retained::unpackHour(copy.data.hourly.hours[1]);
  for (float value : {missingHour.temperature, missingHour.wind, missingHour.rain,
                      missingHour.code, missingHour.gust, missingHour.dust,
                      missingHour.precipitation, missingHour.uv, missingHour.cloud,
                      missingHour.cape, missingHour.aqi, missingHour.feels,
                      missingHour.humidity})
    assert(isnan(value));

  const Pressure::History pressureOut = Retained::unpackPressure(copy.data.pressure);
  assert(!memcmp(&pressureOut, &restored, sizeof(restored)));
  assert(Retained::unpackEvents(copy.data.events, unpacked));
  assert(!memcmp(&unpacked, &events, sizeof(events)));
}