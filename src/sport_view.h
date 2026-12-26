#pragma once
#include <Adafruit_GFX.h>
#include "sport.h"

// Draws the Sport (ATP tour) dashboard. Independent of main.cpp: it takes the
// canvas, the shared fonts and the time, and draws below the shared header.
// For legibility on the X3 no text is smaller than `text` (12 pt).
namespace SportView {
struct Fonts {
  const GFXfont *text, *bold, *heading, *large;  // 12 pt, 12 pt bold, 18 and 24 pt bold.
};

// `now` is Unix time (0 if the clock is not set); `offset` is local time
// minus UTC in minutes; `problem` explains an empty report.
void draw(Adafruit_GFX &g, const Sport::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now, int offset);
}  // namespace SportView
