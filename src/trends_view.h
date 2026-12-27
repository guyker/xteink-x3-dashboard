#pragma once
#include <Adafruit_GFX.h>
#include "sport.h"
#include "trends.h"

namespace TrendsView {
struct Fonts {
  const GFXfont *text, *bold, *heading, *large, *hebrew;
};

void draw(Adafruit_GFX &g, const Trends::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now);
}  // namespace TrendsView
