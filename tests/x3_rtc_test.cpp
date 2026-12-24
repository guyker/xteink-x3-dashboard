#include <cassert>
#include "../src/x3_rtc.h"

int main() {
  uint8_t registers[16] = {0x58, 0x59, 0x23, 0x05, 0x29, 0x02, 0x24};
  int64_t utc;
  assert(X3Rtc::decodeUtc(registers, utc));
  assert(utc == 1709251198);

  registers[2] = 0x52;
  assert(X3Rtc::decodeUtc(registers, utc) && utc == 1709168398);
  registers[2] = 0x72;
  assert(X3Rtc::decodeUtc(registers, utc) && utc == 1709211598);
  registers[0x0f] = 0x80;
  assert(!X3Rtc::decodeUtc(registers, utc));
  registers[0x0f] = 0;
  registers[6] = 0x25;
  assert(!X3Rtc::decodeUtc(registers, utc));
  registers[6] = 0x24;
  registers[1] = 0x1a;
  assert(!X3Rtc::decodeUtc(registers, utc));

  uint8_t unset[16] = {};
  assert(!X3Rtc::decodeUtc(unset, utc));
}
