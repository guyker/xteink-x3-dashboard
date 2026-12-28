#pragma once

// With X3_SD_PROBE=1, powers the microSD card, mounts it read-only on the
// panel's SPI bus, logs the card and its root folder, then returns the bus to
// the panel. Call only before other tasks use the bus. A no-op otherwise.
void probeSdCard();
