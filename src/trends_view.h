#pragma once
#include <Adafruit_GFX.h>
#include "sport.h"
#include "trends.h"

namespace TrendsView {
struct Fonts {
  const GFXfont *text, *bold, *heading, *large, *hebrew;
};

// `now` is 0 when the clock is unknown; `offset` is local minutes from UTC,
// used for the strip's clock times.
void draw(Adafruit_GFX &g, const Trends::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now, int offset);
}  // namespace TrendsView
