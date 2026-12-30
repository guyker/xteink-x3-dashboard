#pragma once
#include <Adafruit_GFX.h>
#include "markets.h"

namespace MarketsView {
// The Markets brief below the top bar: edition, AI or AUTO text and five
// number tiles. `now` is 0 when the clock is unknown.
void draw(Adafruit_GFX &g, const Markets::Report &report, Sport::Problem problem,
          int64_t now, int offset);
}
