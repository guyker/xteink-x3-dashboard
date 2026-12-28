#include <cassert>
#include <cstring>
#include "../src/storage_format.h"

int main() {
  using namespace StorageFormat;
  // Standard CRC-32 check value.
  assert(crc32(reinterpret_cast<const uint8_t *>("123456789"), 9) == 0xCBF43926U);

  const uint32_t first[3] = {1, 2, 3};
  const uint8_t second[5] = {9, 8, 7, 6, 5};
  const Section sections[] = {{1, first, sizeof(first)}, {7, second, sizeof(second)}};
  uint8_t file[256];
  const size_t size = encode(sections, 2, 0xB111D, 42, file, sizeof(file));
  assert(size == encodedSize(sections, 2) && size == 24 + 16 + 12 + 5);
  assert(encode(sections, 2, 0xB111D, 42, file, size - 1) == 0);

  Header header;
  assert(valid(file, size, 0xB111D, &header) && header.sequence == 42);
  uint32_t outFirst[3] = {};
  uint8_t outSecond[5] = {};
  assert(read(file, 1, outFirst, sizeof(outFirst)) && outFirst[2] == 3);
  assert(read(file, 7, outSecond, sizeof(outSecond)) && outSecond[4] == 5);
  // A missing section or a changed size is not read.
  assert(!read(file, 3, outFirst, sizeof(outFirst)));
  assert(!read(file, 1, outSecond, sizeof(outSecond)));

  // Another firmware build, a truncated file or a flipped bit is rejected.
  assert(!valid(file, size, 0xB111E));
  assert(!valid(file, size - 1, 0xB111D));
  file[size - 1] ^= 1;
  assert(!valid(file, size, 0xB111D));
  file[size - 1] ^= 1;

  // The content CRC ignores the sequence number and follows the data.
  const uint32_t crc = contentCrc(sections, 2);
  assert(crc == contentCrc(sections, 2));
  const uint32_t changed[3] = {1, 2, 4};
  const Section edited[] = {{1, changed, sizeof(changed)}, {7, second, sizeof(second)}};
  assert(contentCrc(edited, 2) != crc);

  // The newest valid file is read and the other one is overwritten.
  assert(newest(true, 5, true, 6) == 1 && target(1) == 0);
  assert(newest(true, 6, true, 5) == 0 && target(0) == 1);
  assert(newest(false, 9, true, 1) == 1);
  assert(newest(true, 1, false, 9) == 0);
  assert(newest(false, 0, false, 0) == -1 && target(-1) == 0);
  return 0;
}
