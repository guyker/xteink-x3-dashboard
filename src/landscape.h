#pragma once

namespace Landscape {
// The X3 glass is 792x528. The old portrait layout showed glass pixel (gx, gy)
// at portrait (gy, gx); turning the device a quarter turn gives these mappings.
static const int WIDTH = 792, HEIGHT = 528;

inline void canvasPoint(int glassX, int glassY, bool clockwise, int &x, int &y) {
  if (clockwise) {
    x = WIDTH - 1 - glassX;
    y = glassY;
  } else {
    x = glassX;
    y = HEIGHT - 1 - glassY;
  }
}
}
