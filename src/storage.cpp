// microSD storage (X3_STORAGE): the card session on the panel's SPI bus and the
// two alternating state files in /x3dash/. It never formats the card or writes
// outside that folder.
#include "storage.h"

#include "config.h"

#if X3_STORAGE
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <driver/gpio.h>
#include <esp_app_desc.h>
#include <esp_attr.h>
#include <stdlib.h>
#include "storage_format.h"

namespace Storage {
static constexpr const char *FOLDER = "/x3dash";
static constexpr const char *FILES[2] = {"/x3dash/state-a.bin", "/x3dash/state-b.bin"};
static constexpr uint32_t CARD_HZ = 20000000;
static constexpr uint32_t POWER_SETTLE_MS = 20;
static constexpr size_t MAX_FILE = 12288;
// Saves skipped after a card failure, so a missing card doesn't cost a mount
// attempt on every wake.
static constexpr uint8_t FAILURE_SKIPS = 4;

RTC_DATA_ATTR static uint32_t savedCrc = 0;
RTC_DATA_ATTR static bool savedKnown = false;
RTC_DATA_ATTR static uint8_t skippedSaves = 0;

// Files from another firmware build are ignored: a snapshot layout may differ.
static uint32_t buildId() {
  uint32_t id;
  memcpy(&id, esp_app_get_description()->app_elf_sha256, sizeof(id));
  return id;
}

// Cuts the card's power and returns the bus to the panel. CS is released rather
// than driven HIGH, so it doesn't feed the unpowered card.
static void releaseBus() {
  SPI.end();
  pinMode(PIN_SD_CS, INPUT);
  digitalWrite(PIN_SD_POWER, LOW);
  SPI.begin(PIN_SCK, -1, PIN_MOSI, PIN_CS);  // As EpdBus::begin() set it up.
}

// Powers the card only for this session; releaseBus() powers it down again.
static bool mountCard() {
  gpio_hold_dis(static_cast<gpio_num_t>(PIN_SD_POWER));
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  pinMode(PIN_SD_POWER, OUTPUT);
  digitalWrite(PIN_SD_POWER, HIGH);
  delay(POWER_SETTLE_MS);
  // The panel started the bus without MISO, and SD.begin() reuses a running bus.
  SPI.end();
  SPI.begin(PIN_SCK, PIN_SD_MISO, PIN_MOSI, -1);
  if (SD.begin(PIN_SD_CS, SPI, CARD_HZ, "/sd", 1, false)) return true;
  releaseBus();
  return false;
}

static void unmountCard() {
  SD.end();
  releaseBus();
}

static bool readValid(int index, uint8_t *buffer, uint32_t build, StorageFormat::Header &header) {
  File file = SD.open(FILES[index], FILE_READ);
  if (!file) return false;
  const size_t size = file.size();
  const bool read = size <= MAX_FILE && file.read(buffer, size) == size;
  file.close();
  return read && StorageFormat::valid(buffer, size, build, &header);
}

// Reads both files' headers; returns the newest valid file or -1.
static int newestFile(uint8_t *buffer, uint32_t build, StorageFormat::Header headers[2]) {
  bool valid[2];
  for (int i = 0; i < 2; i++) valid[i] = readValid(i, buffer, build, headers[i]);
  return StorageFormat::newest(valid[0], headers[0].sequence, valid[1], headers[1].sequence);
}

static uint16_t toSections(const Slot *slots, uint16_t count, StorageFormat::Section *sections) {
  if (count > StorageFormat::MAX_SECTIONS) count = StorageFormat::MAX_SECTIONS;
  for (uint16_t i = 0; i < count; i++) sections[i] = {slots[i].id, slots[i].data, slots[i].size};
  return count;
}

bool load(const Slot *slots, uint16_t count) {
  const uint32_t start = millis();
  uint8_t *buffer = static_cast<uint8_t *>(malloc(MAX_FILE));
  if (!buffer) {
    Serial.println("Storage error: no memory to read the card.");
    return false;
  }
  if (!mountCard()) {
    Serial.printf("Storage: no card mounted after %lu ms; starting without saved state.\n",
                  static_cast<unsigned long>(millis() - start));
    free(buffer);
    return false;
  }
  const uint32_t build = buildId();
  StorageFormat::Header headers[2] = {};
  const int file = newestFile(buffer, build, headers);
  bool loaded = file >= 0 && readValid(file, buffer, build, headers[file]);
  unsigned restored = 0;
  if (loaded) {
    for (uint16_t i = 0; i < count; i++) {
      memset(slots[i].data, 0, slots[i].size);
      if (StorageFormat::read(buffer, slots[i].id, slots[i].data, slots[i].size)) restored++;
    }
    StorageFormat::Section sections[StorageFormat::MAX_SECTIONS];
    savedCrc = StorageFormat::contentCrc(sections, toSections(slots, count, sections));
    savedKnown = true;
  }
  unmountCard();
  free(buffer);
  if (loaded)
    Serial.printf("Storage: restored %u of %u sections from %s (sequence %lu) in %lu ms.\n",
                  restored, count, FILES[file], static_cast<unsigned long>(headers[file].sequence),
                  static_cast<unsigned long>(millis() - start));
  else
    Serial.printf("Storage: no saved state for this firmware on the card (%lu ms).\n",
                  static_cast<unsigned long>(millis() - start));
  return loaded;
}

void save(const Slot *slots, uint16_t count) {
  StorageFormat::Section sections[StorageFormat::MAX_SECTIONS];
  count = toSections(slots, count, sections);
  const uint32_t crc = StorageFormat::contentCrc(sections, count);
  if (savedKnown && crc == savedCrc) {
    Serial.println("Storage: state unchanged; not written.");
    return;
  }
  if (skippedSaves > 0) {
    skippedSaves--;
    Serial.printf("Storage: skipping the save after a card failure (%u more).\n", skippedSaves);
    return;
  }
  const uint32_t start = millis();
  uint8_t *buffer = static_cast<uint8_t *>(malloc(MAX_FILE));
  if (!buffer) {
    Serial.println("Storage error: no memory to write the card.");
    return;
  }
  bool saved = false;
  int target = 0;
  uint32_t sequence = 1;
  size_t size = 0;
  if (mountCard()) {
    if (!SD.exists(FOLDER)) SD.mkdir(FOLDER);
    const uint32_t build = buildId();
    StorageFormat::Header headers[2] = {};
    const int newest = newestFile(buffer, build, headers);
    target = StorageFormat::target(newest);
    if (newest >= 0) sequence = headers[newest].sequence + 1;
    size = StorageFormat::encode(sections, count, build, sequence, buffer, MAX_FILE);
    File file = size ? SD.open(FILES[target], FILE_WRITE) : File();
    if (file) {
      const bool written = file.write(buffer, size) == size;
      file.close();
      StorageFormat::Header check;
      saved = written && readValid(target, buffer, build, check) && check.sequence == sequence;
    }
    unmountCard();
  }
  free(buffer);
  const unsigned long elapsed = static_cast<unsigned long>(millis() - start);
  if (saved) {
    savedCrc = crc;
    savedKnown = true;
    Serial.printf("Storage: saved %s (%u bytes, sequence %lu) in %lu ms.\n", FILES[target],
                  static_cast<unsigned>(size), static_cast<unsigned long>(sequence), elapsed);
  } else {
    skippedSaves = FAILURE_SKIPS;
    Serial.printf("Storage error: could not save the state after %lu ms; skipping the next %u saves.\n",
                  elapsed, FAILURE_SKIPS);
  }
}
}
#else
namespace Storage {
bool load(const Slot *, uint16_t) { return false; }
void save(const Slot *, uint16_t) {}
}
#endif
