#pragma once
#include <stdint.h>

// BQ27220 fuel-gauge values for the header battery gauge.
namespace Battery {
static const uint8_t GAUGE_ADDRESS = 0x55;
static const uint8_t REG_CURRENT = 0x0C;          // Signed mA; positive while charging.
static const uint8_t REG_STATE_OF_CHARGE = 0x2C;  // Percent.
static const int LOW_PERCENT = 20;
static const int CRITICAL_PERCENT = 10;
// Ignores small positive readings as noise; the X3 has no charger status pin.
static const int16_t CHARGING_MA = 10;

struct Reading {
  int8_t percent = -1;  // -1 when the gauge did not answer or was implausible.
  bool charging = false;
};

inline Reading decode(uint16_t stateOfCharge, uint16_t currentWord) {
  Reading reading;
  if (stateOfCharge > 100) return reading;
  reading.percent = static_cast<int8_t>(stateOfCharge);
  reading.charging = static_cast<int16_t>(currentWord) >= CHARGING_MA;
  return reading;
}

inline bool known(const Reading &reading) { return reading.percent >= 0; }

inline bool low(const Reading &reading) {
  return known(reading) && reading.percent <= LOW_PERCENT && !reading.charging;
}

// Header gauge stages as the battery drains; charging suppresses warnings.
enum class Level : uint8_t { Unknown, Normal, Low, Critical };

inline Level level(const Reading &reading) {
  if (!known(reading)) return Level::Unknown;
  if (!low(reading)) return Level::Normal;
  return reading.percent <= CRITICAL_PERCENT ? Level::Critical : Level::Low;
}

// Filled width inside a track; any charge keeps a visible minimum sliver.
inline int16_t fillWidth(int16_t track, int percent, int16_t minimum = 4) {
  if (track <= 0 || percent <= 0) return 0;
  if (percent > 100) percent = 100;
  const int16_t fill = static_cast<int16_t>((track * percent + 50) / 100);
  return fill < minimum ? (minimum < track ? minimum : track) : fill;
}
}
