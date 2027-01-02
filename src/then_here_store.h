#pragma once

#include "then_here.h"

namespace ThenHereStore {
void restore(ThenHere::Report &report);
bool refresh(ThenHere::Report &report);
const uint8_t *ad(uint32_t id);  // Read with dashboardMutex held.
}
