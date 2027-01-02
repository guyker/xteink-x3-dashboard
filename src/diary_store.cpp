// Diary history, sleep retention and on-demand serial CSV export.
#include "diary_store.h"

#include <Arduino.h>
#include <Preferences.h>
#include "config.h"
#include "diary_view.h"
#include "retained_value.h"
#include "schedule.h"

namespace DiaryStore {
using Diary::Day;
using Record = RetainedValue::Snapshot<Day>;
static_assert(sizeof(Record) <= 56, "Diary exceeds its RTC budget");
RTC_NOINIT_ATTR static RetainedValue::NoInit<Record> retained;
static Day today, history[Diary::DAYS];
static uint8_t opens[Diary::VIEWS];
static bool timerWake, powerWake, abnormalReset, storageReady;
static Preferences storage;

static uint32_t localDay() {
  const int64_t now = time(nullptr);
  return Schedule::clockValid(now) && DeviceProfile::ZONE.covered(now)
      ? static_cast<uint32_t>((now + DeviceProfile::ZONE.offset(now) * 60) / 86400) : 0;
}

static void key(unsigned slot, char (&out)[8]) {
  snprintf(out, sizeof(out), "v1_%02u", slot);
}

void begin(bool deepWake, bool timer, bool power, bool abnormal) {
  timerWake = timer;
  powerWake = power;
  abnormalReset = abnormal;
  if (!deepWake || !RetainedValue::restore(retained.value, today) || !Diary::valid(today))
    today = {};
  storageReady = storage.begin("x3diary");
  if (!storageReady) {
    Serial.println("Diary: could not open NVS history.");
    return;
  }
  for (unsigned i = 0; i < Diary::DAYS; ++i) {
    char name[8];
    key(i, name);
    if (!storage.isKey(name)) continue;
    Record record;
    Day day;
    if (storage.getBytes(name, &record, sizeof(record)) == sizeof(record) &&
        RetainedValue::restore(record, day) && Diary::valid(day) && Diary::slot(day.date) == i)
      history[i] = day;
    else
      Serial.printf("Diary: invalid history record %u.\n", i);
  }
}

void opened(Navigation::View view) {
  const auto i = static_cast<unsigned>(view);
  if (i < Diary::VIEWS && opens[i] != UINT8_MAX) ++opens[i];
}

static Day current(uint32_t date, const Battery::Reading &battery, const Diary::Session &session) {
  Day day;
  if (!date || (today.date && date < today.date)) return day;
  if (today.date == date) day = today;
  day.date = date;
  Diary::record(day, timerWake, powerWake, abnormalReset, millis() / 1000,
                battery.percent, battery.charging, session);
  for (unsigned i = 0; i < Diary::VIEWS; ++i) {
    const unsigned total = day.opens[i] + opens[i];
    day.opens[i] = total > UINT8_MAX ? UINT8_MAX : total;
  }
  return day;
}

void draw(const Battery::Reading &battery, const Diary::Session &session) {
  const auto day = current(localDay(), battery, session);
  if (today.date && day.date > today.date) history[Diary::slot(today.date)] = today;
  DiaryView::draw(day, history);
}

void finish(const Battery::Reading &battery, const Diary::Session &session) {
  const auto day = current(localDay(), battery, session);
  if (!day.date) return;
  if (today.date && day.date > today.date && storageReady) {
    char name[8];
    key(Diary::slot(today.date), name);
    Record record;
    RetainedValue::save(record, today);
    if (storage.putBytes(name, &record, sizeof(record)) != sizeof(record)) {
      Serial.println("Diary: daily summary write failed; retaining it for retry.");
      return;
    }
  }
  RetainedValue::save(retained.value, day);
}

void pollExport(const Battery::Reading &battery, const Diary::Session &session) {
  if (!Serial.available() || Serial.read() != 'D') return;
  const auto live = current(localDay(), battery, session);
  if (!live.date) {
    Serial.println("Diary: CSV unavailable until the clock is set.");
    return;
  }
  Serial.println("Diary CSV begin");
  Serial.print("date,wakes,timer,power,abnormal,awake_s,battery_pct,charging_seen,"
               "wifi_ok,wifi_failed,rssi_dbm,feeds_ok,feeds_failed,failed_feed_mask");
  const char *views[] = {"weather", "hourly", "sport", "surf", "outside", "trends",
                         "prediction", "markets", "tech", "wsl", "diary", "then_here"};
  static_assert(sizeof(views) / sizeof(*views) == Diary::VIEWS);
  for (const auto *name : views) Serial.printf(",opens_%s", name);
  Serial.println();
  for (unsigned age = Diary::DAYS; age-- > 0;) {
    const auto wanted = live.date - age;
    const auto &day = !age ? live : today.date == wanted ? today : history[Diary::slot(wanted)];
    if (day.date != wanted) continue;
    const time_t epoch = static_cast<time_t>(day.date) * 86400;
    tm calendar;
    char iso[11], battery[5] = {}, rssi[6] = {};
    if (!gmtime_r(&epoch, &calendar) || !strftime(iso, sizeof(iso), "%F", &calendar)) continue;
    if (day.battery >= 0) snprintf(battery, sizeof(battery), "%d", day.battery);
    if (day.rssi < 0) snprintf(rssi, sizeof(rssi), "%d", day.rssi);
    Serial.printf("%s,%u,%u,%u,%u,%lu,%s,%u,%u,%u,%s,%u,%u,%u",
                  iso, day.wakes, day.timer, day.power, day.abnormal,
                  static_cast<unsigned long>(day.awakeSeconds), battery, day.charged,
                  day.wifiOk, day.wifiFailed, rssi, day.feedsOk, day.feedsFailed, day.failedFeeds);
    for (uint8_t count : day.opens) Serial.printf(",%u", count);
    Serial.println();
  }
  Serial.println("Diary CSV end");
}
}
