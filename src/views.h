#pragma once

#include "dashboard.h"
#include "navigation.h"

// Draws `view` on the canvas; the caller holds dashboardMutex.
void drawView(const Dashboard &data, Navigation::View view);
// The view's name in serial logs ("Weather", "Outside", ...).
const char *viewName(Navigation::View view);
