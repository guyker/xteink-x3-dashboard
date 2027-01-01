#pragma once
#include <stddef.h>
#include <stdint.h>

namespace ProfileClock {

struct Transition {
  int64_t at;
  int offset;
};

struct Zone {
  const Transition *changes = nullptr;
  size_t count = 0;
  int64_t end = 0;
  int fixed = 0;

  constexpr Zone(int offset) : fixed(offset) {}
  constexpr Zone(const Transition *changes, size_t count, int64_t end)
      : changes(changes), count(count), end(end) {}

  size_t after(int64_t epoch) const {
    size_t first = 0, last = count;
    while (first < last) {
      const size_t middle = first + (last - first) / 2;
      if (changes[middle].at <= epoch) first = middle + 1;
      else last = middle;
    }
    return first;
  }

  int offset(int64_t epoch) const {
    if (!count) return fixed;
    const size_t next = after(epoch);
    return changes[next ? next - 1 : 0].offset;
  }

  int64_t nextChange(int64_t epoch, int64_t limit) const {
    const size_t next = after(epoch);
    return next < count && changes[next].at < limit ? changes[next].at : limit;
  }

  bool covered(int64_t epoch) const {
    return !count || (epoch >= changes[0].at && epoch < end);
  }

  // In a repeated hour prefer the occurrence closest to the reference UTC.
  int64_t utcMinute(int64_t local, int64_t reference) const {
    const int64_t first = local - offset((local - 1440) * 60);
    const int64_t second = local - offset((local + 1440) * 60);
    if (second + offset(second * 60) != local) return first;
    if (first + offset(first * 60) != local) return second;
    const int64_t anchor = reference / 60;
    const int64_t firstGap = first < anchor ? anchor - first : first - anchor;
    const int64_t secondGap = second < anchor ? anchor - second : second - anchor;
    return secondGap < firstGap ? second : first;
  }
};

}
