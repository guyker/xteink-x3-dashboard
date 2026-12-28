#pragma once
#include <stddef.h>
#include <stdint.h>

// The retained snapshots, saved on the microSD card before deep sleep and
// restored from it after a cold boot or power loss (X3_STORAGE=1). Both calls
// use the SPI bus shared with the panel: call them only from the loop task,
// never while the refresh worker runs.
namespace Storage {
struct Slot {
  uint16_t id;  // Stable on the card: never reuse an id for another layout.
  void *data;
  uint32_t size;
};

// Fills the slots from the newest valid state file written by this firmware
// build. Returns false, leaving the slots untouched, when there is none.
bool load(const Slot *slots, uint16_t count);

// Writes the slots when they changed since the last load or save.
void save(const Slot *slots, uint16_t count);
}
