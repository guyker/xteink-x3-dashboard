// Fetches the day's Gazette on an existing refresh, caches it in NVS for
// offline reads and keeps its photo bitmap in RAM (and LittleFS when mounted).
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
static uint8_t bitmap[ThenHere::PHOTO_BYTES];
static uint32_t bitmapId;
// Static, not locals: the refresh worker's 12 KB stack can't hold these copies.
static ThenHere::Report scratch;
static Record record;
static constexpr char KEY[] = "v2", OLD_KEY[] = "v1";
static constexpr char IMAGE[] = "/then-here-photo.bin", TEMP[] = "/then-here-photo.tmp";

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
  if (storage.isKey(OLD_KEY)) storage.remove(OLD_KEY);  // The pre-Gazette layout.
  if (!storage.isKey(KEY)) return;
  if (storage.getBytes(KEY, &record, sizeof(record)) != sizeof(record) ||
      !RetainedValue::restore(record, scratch) || !ThenHere::valid(scratch)) {
    Serial.println("Then & Here: invalid cached edition.");
    return;
  }
  report = scratch;
  if (!report.photo || !mountImages()) return;
  File image = LittleFS.open(IMAGE);
  if (image && image.size() == sizeof(bitmap) &&
      image.read(bitmap, sizeof(bitmap)) == sizeof(bitmap) &&
      ThenHere::photoId(bitmap) == report.photo)
    bitmapId = report.photo;
  else
    Serial.println("Then & Here: cached photo absent or invalid.");
}

static void cacheImage(const uint8_t *bytes) {
  if (!mountImages()) return;
  File file = LittleFS.open(TEMP, "w");
  const bool written = file && file.write(bytes, sizeof(bitmap)) == sizeof(bitmap);
  file.close();
  if (!written || !LittleFS.rename(TEMP, IMAGE)) {
    Serial.println("Then & Here: could not cache photo.");
    LittleFS.remove(TEMP);
  }
}

static void fetchPhoto(uint32_t id) {
  if (!id || id == bitmapId) return;
  const char *const digest = X3_THEN_HERE_URL;
  const char *slash = strrchr(digest, '/');
  char url[300];
  if (!slash) {
    Serial.println("Then & Here: photo URL has no directory.");
    return;
  }
  const int size = snprintf(url, sizeof(url), "%.*s/then-here-photos/%08lx.bin",
                            static_cast<int>(slash - digest), digest,
                            static_cast<unsigned long>(id));
  String body;
  if (size < 0 || size >= static_cast<int>(sizeof(url)) ||
      !fetchUrl(url, body) || body.length() != sizeof(bitmap) ||
      ThenHere::photoId(reinterpret_cast<const uint8_t *>(body.c_str())) != id) {
    Serial.println("Then & Here: photo unavailable or invalid; skipping its section.");
    return;
  }
  const auto *bytes = reinterpret_cast<const uint8_t *>(body.c_str());
  cacheImage(bytes);
  xSemaphoreTake(dashboardMutex, portMAX_DELAY);
  memcpy(bitmap, bytes, sizeof(bitmap));
  bitmapId = id;
  xSemaphoreGive(dashboardMutex);
  Serial.printf("Then & Here: photo %08lx loaded.\n", static_cast<unsigned long>(id));
}

bool refresh(ThenHere::Report &report) {
  String body;
  if (!fetchUrl(X3_THEN_HERE_URL, body) || !ThenHere::parse(body.c_str(), scratch) ||
      !ThenHere::current(scratch, time(nullptr))) {
    Serial.println("Then & Here: no current edition; keeping the previous one.");
    return false;
  }
  body = String();
  fetchPhoto(scratch.photo);
  if (!memcmp(&report, &scratch, sizeof(report))) return true;
  if (storageReady) {
    RetainedValue::save(record, scratch);
    if (storage.putBytes(KEY, &record, sizeof(record)) != sizeof(record))
      Serial.println("Then & Here: could not cache edition.");
  }
  report = scratch;
  Serial.printf("Then & Here: edition loaded (sections %s).\n", report.order);
  return true;
}

void loadPhoto(const ThenHere::Report &report) { fetchPhoto(report.photo); }

const uint8_t *photo(uint32_t id) { return id && id == bitmapId ? bitmap : nullptr; }
}
