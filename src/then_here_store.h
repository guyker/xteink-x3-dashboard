#pragma once

#include "then_here.h"

namespace ThenHereStore {
void restore(ThenHere::Report &report);
bool refresh(ThenHere::Report &report);
// Fetches the current edition's photo again when neither RAM nor LittleFS kept it.
void loadPhoto(const ThenHere::Report &report);
const uint8_t *photo(uint32_t id);  // Read with dashboardMutex held.
}
