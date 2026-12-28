// Read-only microSD probe (X3_SD_PROBE): checks that the card mounts on the
// SPI bus it shares with the panel. It never writes to or formats the card.
#include "sd_probe.h"

#include "config.h"

#if X3_SD_PROBE
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <driver/gpio.h>

static constexpr uint32_t SD_PROBE_HZ = 20000000;
static constexpr uint32_t SD_POWER_SETTLE_MS = 20;
static constexpr int SD_LIST_LIMIT = 10;

static void listRoot() {
  File root = SD.open("/");
  if (!root || !root.isDirectory()) {
    Serial.println("SD probe: root folder unreadable.");
    return;
  }
  int listed = 0;
  for (File entry = root.openNextFile(); entry; entry = root.openNextFile()) {
    if (listed++ == SD_LIST_LIMIT) {
      Serial.println("SD probe:   ...");
      break;
    }
    Serial.printf("SD probe:   %s%s %llu bytes\n", entry.name(), entry.isDirectory() ? "/" : "",
                  static_cast<unsigned long long>(entry.size()));
  }
}

void probeSdCard() {
  const uint32_t start = millis();
  // The card stays powered while awake, as in the factory firmware: an
  // unpowered card can hold the shared SCK/MOSI lines low.
  gpio_hold_dis(static_cast<gpio_num_t>(PIN_SD_POWER));
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  pinMode(PIN_SD_POWER, OUTPUT);
  digitalWrite(PIN_SD_POWER, HIGH);
  delay(SD_POWER_SETTLE_MS);
  // The panel started the bus without MISO, and SD.begin() reuses a running bus.
  SPI.end();
  SPI.begin(PIN_SCK, PIN_SD_MISO, PIN_MOSI, -1);
  const bool mounted = SD.begin(PIN_SD_CS, SPI, SD_PROBE_HZ, "/sd", 2, false);
  const uint32_t mountMs = millis() - start;
  if (mounted) {
    static const char *const TYPES[] = {"none", "MMC", "SDSC", "SDHC/SDXC", "unknown"};
    const uint8_t type = SD.cardType();
    Serial.printf("SD probe: mounted in %lu ms; %s card, %llu MB; FAT volume %llu MB, %llu MB used.\n",
                  static_cast<unsigned long>(mountMs), TYPES[type < 4 ? type : 4],
                  static_cast<unsigned long long>(SD.cardSize() >> 20),
                  static_cast<unsigned long long>(SD.totalBytes() >> 20),
                  static_cast<unsigned long long>(SD.usedBytes() >> 20));
    listRoot();
    SD.end();
  } else {
    Serial.printf("SD probe: no card mounted after %lu ms (absent, unpowered or not FAT).\n",
                  static_cast<unsigned long>(mountMs));
  }
  SPI.end();
  digitalWrite(PIN_SD_CS, HIGH);
  SPI.begin(PIN_SCK, -1, PIN_MOSI, PIN_CS);  // As EpdBus::begin() set it up.
  Serial.printf("SD probe: done in %lu ms; bus returned to the panel.\n",
                static_cast<unsigned long>(millis() - start));
}
#else
void probeSdCard() {}
#endif
