#pragma once
#include <Adafruit_GFX.h>
#include "tech.h"

namespace TechView {
// The Tech & AI brief below the top bar: lead story, Dev and Investor radars
// and the takeaway. `now` is 0 when the clock is unknown. When the digest has a
// story page (or `qrAlways`), `page` is drawn as a QR code of `qrScale`
// pixels per module.
void draw(Adafruit_GFX &g, const Tech::Report &report, Sport::Problem problem, int64_t now,
          int offset, const char *page, int qrScale, bool qrAlways = false);
}
