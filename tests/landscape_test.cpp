#include <cassert>
#include "../src/landscape.h"

int main() {
  int x = 0, y = 0;
  Landscape::canvasPoint(0, 0, false, x, y);
  assert(x == 0 && y == 527);
  Landscape::canvasPoint(791, 527, false, x, y);
  assert(x == 791 && y == 0);
  Landscape::canvasPoint(0, 0, true, x, y);
  assert(x == 791 && y == 0);
  Landscape::canvasPoint(791, 527, true, x, y);
  assert(x == 0 && y == 527);
}
