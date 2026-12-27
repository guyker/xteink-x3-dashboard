#include <cassert>
#include <cstring>
#include <new>
#include "../src/retained_value.h"

struct Pair {
  uint8_t view, index;
};

int main() {
  using namespace RetainedValue;
  Snapshot<Pair> snapshot;
  memset(&snapshot, 0xA5, sizeof(snapshot));  // Uninitialized RTC memory.
  Pair value = {7, 7};
  assert(!restore(snapshot, value) && value.view == 7 && value.index == 7);

  save(snapshot, Pair{3, 1});
  assert(restore(snapshot, value) && value.view == 3 && value.index == 1);

  // A corrupted value or magic is rejected and leaves the default untouched.
  snapshot.value.index = 0;
  value = Pair{0, 0};
  assert(!restore(snapshot, value) && value.view == 0);
  save(snapshot, Pair{3, 1});
  snapshot.magic ^= 1;
  assert(!restore(snapshot, value) && value.view == 0);

  // A different layout never matches.
  assert(magic<Pair>() != magic<uint32_t>());

  // Boot-time construction must not overwrite bytes kept during deep sleep,
  // even when the value type has default member initializers.
  struct Defaults {
    uint8_t view = 0;
    float wind = 0;
  };
  alignas(NoInit<Snapshot<Defaults>>) unsigned char rtc[sizeof(NoInit<Snapshot<Defaults>>)];
  memset(rtc, 0x5A, sizeof(rtc));
  new (rtc) NoInit<Snapshot<Defaults>>;
  for (unsigned char byte : rtc) assert(byte == 0x5A);
  return 0;
}
