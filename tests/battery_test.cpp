#include <cassert>
#include "../src/battery.h"

int main() {
  const auto half = Battery::decode(50, static_cast<uint16_t>(-80));
  assert(half.percent == 50 && !half.charging && !Battery::low(half));
  assert(!Battery::known(Battery::decode(101, 0)));
  assert(!Battery::known(Battery::decode(0xFFFF, 0)));

  const auto charging = Battery::decode(15, 420);
  assert(charging.charging && !Battery::low(charging));
  assert(!Battery::decode(15, 9).charging);
  assert(Battery::low(Battery::decode(20, 0)) && !Battery::low(Battery::decode(21, 0)));

  assert(Battery::fillWidth(200, 0) == 0);
  assert(Battery::fillWidth(200, 1) == 4);
  assert(Battery::fillWidth(200, 72) == 144);
  assert(Battery::fillWidth(200, 100) == 200);
  assert(Battery::fillWidth(200, 150) == 200);
  assert(Battery::fillWidth(3, 50) == 3);
  return 0;
}
