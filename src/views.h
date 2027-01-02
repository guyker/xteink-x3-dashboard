#pragma once

#include "dashboard.h"
#include "navigation.h"

// Draws `view` (at `page` for paged views) on the canvas; the caller holds dashboardMutex.
void drawView(const Dashboard &data, Navigation::View view, uint8_t page = 0);
// How many pages Confirm steps through on `view` (1 for most); hold dashboardMutex.
uint8_t viewPages(const Dashboard &data, Navigation::View view);
// The view's name in serial logs ("Weather", "Outside", ...).
const char *viewName(Navigation::View view);
