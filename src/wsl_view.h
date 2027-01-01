#pragma once
#include <Adafruit_GFX.h>
#include "wsl.h"

namespace WslView {
void draw(Adafruit_GFX &g, const Wsl::Report &report, Sport::Problem problem, int64_t now);
}
