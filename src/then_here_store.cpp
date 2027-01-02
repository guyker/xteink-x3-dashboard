// Fetches the curated edition on an existing refresh and caches it for offline reads.
#include "then_here_store.h"

#include <LittleFS.h>
#include <Preferences.h>
#include "app_state.h"
#include "config.h"
#include "retained_value.h"
#include "weather_fetch.h"

namespace ThenHereStore {
using Record = RetainedValue::Snapshot<ThenHere::Report>;
static Preferences storage;
static bool storageReady, fsAttempted, fsReady;
static uint8_t bitmap[ThenHere::AD_BYTES];
static uint32_t bitmapId;
static constexpr char IMAGE[] = "/then-here-ad.bin", TEMP[] = "/then-here-ad.tmp";

static bool mountImages() {
  if (!fsAttempted) {
    fsAttempted = true;
    fsReady = LittleFS.begin(false);
    if (!fsReady) Serial.println("Then & Here: LittleFS unavailable; not formatting.");
  }
  return fsReady;
}

void restore(ThenHere::Report &report) {
  storageReady = storage.begin("x3newspaper");
  if (!storageReady) {
    Serial.println("Then & Here: NVS edition cache unavailable.");
    return;
  }
  if (!storage.isKey("v1")) return;
  ThenHere::Report cached;
  const size_t size = storage.getBytesLength("v1");
  bool restored = false;
  if (size == sizeof(Record)) {
    Record record;
    restored = storage.getBytes("v1", &record, sizeof(record)) == sizeof(record) &&
               RetainedValue::restore(record, cached);
  } else if (size == sizeof(RetainedValue::Snapshot<ThenHere::Edition>)) {
    RetainedValue::Snapshot<ThenHere::Edition> record;
    restored = storage.getBytes("v1", &record, sizeof(record)) == sizeof(record) &&
               RetainedValue::restore(record, static_cast<ThenHere::Edition &>(cached));
  }
  if (!restored || !ThenHere::valid(cached)) {
    Serial.println("Then & Here: invalid cached edition.");
    return;
  }
  report = cached;
  if (!cached.ad || !mountImages()) return;
  File image = LittleFS.open(IMAGE);
  if (image && image.size() == sizeof(bitmap) &&
      image.read(bitmap, sizeof(bitmap)) == sizeof(bitmap) &&
      ThenHere::adId(bitmap) == cached.ad)
    bitmapId = cached.ad;
  else
    Serial.println("Then & Here: cached ad absent or invalid.");
}

static void cacheImage(const uint8_t *bytes) {
  if (!mountImages()) return;
  File file = LittleFS.open(TEMP, "w");
  const bool written = file && file.write(bytes, sizeof(bitmap)) == sizeof(bitmap);
  file.close();
  if (!written || !LittleFS.rename(TEMP, IMAGE)) {
    Serial.println("Then & Here: could not cache ad.");
    LittleFS.remove(TEMP);
  }
}

static void fetchImage(uint32_t id) {
  if (!id || id == bitmapId) return;
  const char *const digest = X3_THEN_HERE_URL;
  const char *slash = strrchr(digest, '/');
  char url[300];
  if (!slash) {
    Serial.println("Then & Here: ad URL has no directory.");
    return;
  }
  const int size = snprintf(url, sizeof(url), "%.*s/then-here-ads/%08lx.bin",
                            static_cast<int>(slash - digest), digest,
                            static_cast<unsigned long>(id));
  String body;
  if (size < 0 || size >= static_cast<int>(sizeof(url)) ||
      !fetchUrl(url, body) || body.length() != sizeof(bitmap) ||
      ThenHere::adId(reinterpret_cast<const uint8_t *>(body.c_str())) != id) {
    Serial.println("Then & Here: ad unavailable or invalid; using headlines.");
    return;
  }
  const auto *bytes = reinterpret_cast<const uint8_t *>(body.c_str());
  cacheImage(bytes);
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  memcpy(bitmap, bytes, sizeof(bitmap));
  bitmapId = id;
  xSemaphoreGive(dashboardMutex);
}

bool refresh(ThenHere::Report &report) {
  String body;
  ThenHere::Report next;
  if (!fetchUrl(X3_THEN_HERE_URL, body) || !ThenHere::parse(body.c_str(), next) ||
      !ThenHere::current(next, time(nullptr))) {
    Serial.println("Then & Here: no current edition; keeping the previous one.");
    return false;
  }
  body = String();
  fetchImage(next.ad);
  if (storageReady) {
    Record record;
    RetainedValue::save(record, next);
    if (storage.putBytes("v1", &record, sizeof(record)) != sizeof(record))
      Serial.println("Then & Here: could not cache edition.");
  }
  report = next;
  return true;
}

const uint8_t *ad(uint32_t id) { return id && id == bitmapId ? bitmap : nullptr; }
}
