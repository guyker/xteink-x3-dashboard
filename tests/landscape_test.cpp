#include <cassert>
#include <cstdint>
#include "../src/landscape.h"

int main() {
  int x = 0, y = 0;
  Landscape::canvasPoint(0, 0, false, x, y);
  assert(x == 0 && y == 0);
  Landscape::canvasPoint(791, 527, false, x, y);
  assert(x == 791 && y == 527);
  Landscape::canvasPoint(0, 0, true, x, y);
  assert(x == 791 && y == 527);
  Landscape::canvasPoint(791, 527, true, x, y);
  assert(x == 0 && y == 0);

  uint8_t frame[] = {0x80, 0x20, 0x04, 0x01};
  Landscape::rotate180(frame, sizeof(frame));
  assert(frame[0] == 0x80 && frame[1] == 0x20 &&
         frame[2] == 0x04 && frame[3] == 0x01);
  uint8_t asymmetric[] = {0x80, 0x00, 0x00};
  Landscape::rotate180(asymmetric, sizeof(asymmetric));
  assert(asymmetric[0] == 0 && asymmetric[1] == 0 && asymmetric[2] == 0x01);
  Landscape::rotate180(asymmetric, sizeof(asymmetric));
  assert(asymmetric[0] == 0x80 && asymmetric[1] == 0 && asymmetric[2] == 0);

  uint8_t panel[Landscape::WIDTH / 8 * Landscape::HEIGHT] = {};
  panel[17 * (Landscape::WIDTH / 8) + 3] = 0x08;
  Landscape::rotate180(panel, sizeof(panel));
  assert(panel[510 * (Landscape::WIDTH / 8) + 95] == 0x10);
  Landscape::rotate180(panel, sizeof(panel));
  assert(panel[17 * (Landscape::WIDTH / 8) + 3] == 0x08);
}
