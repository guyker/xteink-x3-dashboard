#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <type_traits>

// A small value kept in RTC memory across deep sleep, guarded by a checksum
// so uninitialized or corrupted contents are rejected.
namespace RetainedValue {
template <typename T>
struct Snapshot {
  static_assert(std::is_trivially_copyable<T>::value, "retained value must be plain data");
  uint32_t magic, checksum;
  T value;
};

// Storage for an RTC_NOINIT_ATTR variable. Default member initializers in T
// would otherwise make the startup code construct it on every boot, overwriting
// what was kept during deep sleep. The empty constructor leaves the bytes alone.
template <typename T>
union NoInit {
  NoInit() {}
  T value;
};

// The size is mixed into the magic so a changed layout is never accepted.
template <typename T>
constexpr uint32_t magic() { return 0x52564C00U ^ static_cast<uint32_t>(sizeof(T)); }

template <typename T>
inline uint32_t checksum(const T &value) {
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&value);
  uint32_t result = 2166136261U;
  for (size_t i = 0; i < sizeof(T); i++) {
    result ^= bytes[i];
    result *= 16777619U;
  }
  return result;
}

template <typename T>
inline void save(Snapshot<T> &snapshot, const T &value) {
  memcpy(&snapshot.value, &value, sizeof(T));
  snapshot.magic = magic<T>();
  snapshot.checksum = checksum(snapshot.value);
}

template <typename T>
inline bool restore(const Snapshot<T> &snapshot, T &value) {
  if (snapshot.magic != magic<T>() || snapshot.checksum != checksum(snapshot.value)) return false;
  memcpy(&value, &snapshot.value, sizeof(T));
  return true;
}
}
