#pragma once
#include <Adafruit_GFX.h>
#include "surf.h"

// Draws the Surf dashboard. Independent of main.cpp: it takes the canvas, the
// shared fonts and the time, and draws below the shared header.
namespace SurfView {
struct Fonts {
  const GFXfont *small, *smallBold, *text, *bold, *heading;  // 9, 9 bold, 12, 12 bold, 18 bold pt.
};

// `now` is Unix time (0 if the clock is not set); `offset` is local time
// minus UTC in minutes; `problem` explains an empty report.
void draw(Adafruit_GFX &g, const Surf::Report &report, Sport::Problem problem,
          const Fonts &fonts, int64_t now, int offset);
}  // namespace SurfView
