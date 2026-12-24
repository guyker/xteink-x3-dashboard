#pragma once

#include <stddef.h>
#include <stdint.h>

namespace Landscape {
// Landscape mapping derived from the verified portrait mapping on this X3.
static const int WIDTH = 792, HEIGHT = 528;

inline void canvasPoint(int glassX, int glassY, bool clockwise, int &x, int &y) {
  if (clockwise) {
    x = WIDTH - 1 - glassX;
    y = HEIGHT - 1 - glassY;
  } else {
    x = glassX;
    y = glassY;
  }
}

inline uint8_t reverseBits(uint8_t value) {
  value = static_cast<uint8_t>((value >> 4) | (value << 4));
  value = static_cast<uint8_t>(((value & 0xCC) >> 2) | ((value & 0x33) << 2));
  return static_cast<uint8_t>(((value & 0xAA) >> 1) | ((value & 0x55) << 1));
}

inline void rotate180(uint8_t *frame, size_t size) {
  for (size_t i = 0; i < size / 2; i++) {
    const uint8_t first = frame[i];
    frame[i] = reverseBits(frame[size - 1 - i]);
    frame[size - 1 - i] = reverseBits(first);
  }
  if (size % 2 != 0) frame[size / 2] = reverseBits(frame[size / 2]);
}
}
