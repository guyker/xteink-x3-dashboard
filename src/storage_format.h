#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The dashboard state file kept on the microSD card: a header, a section table
// and the raw bytes of each retained snapshot. Each snapshot keeps its own
// magic and checksum; the file adds a CRC32, the firmware build it came from
// and a sequence number, so two alternating files (A/B) survive a torn write.
namespace StorageFormat {
constexpr uint32_t MAGIC = 0x53443358;  // "X3DS"
constexpr uint16_t VERSION = 1;
constexpr uint16_t MAX_SECTIONS = 16;

struct Header {
  uint32_t magic;
  uint16_t version, sections;
  uint32_t build, sequence, payloadSize, payloadCrc;
};
static_assert(sizeof(Header) == 24, "Header layout must not change silently");

struct Entry {
  uint16_t id, reserved;
  uint32_t size;
};
static_assert(sizeof(Entry) == 8, "Section entry layout must not change silently");

struct Section {
  uint16_t id;
  const void *data;
  uint32_t size;
};

inline uint32_t crc32(const uint8_t *data, size_t size, uint32_t crc = 0) {
  crc = ~crc;
  for (size_t i = 0; i < size; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}

inline size_t encodedSize(const Section *sections, uint16_t count) {
  size_t size = sizeof(Header) + count * sizeof(Entry);
  for (uint16_t i = 0; i < count; i++) size += sections[i].size;
  return size;
}

// Writes the file image into `out`; returns its size, or 0 if it doesn't fit.
inline size_t encode(const Section *sections, uint16_t count, uint32_t build, uint32_t sequence,
                     uint8_t *out, size_t capacity) {
  const size_t size = encodedSize(sections, count);
  if (count > MAX_SECTIONS || size > capacity) return 0;
  uint8_t *cursor = out + sizeof(Header);
  for (uint16_t i = 0; i < count; i++) {
    const Entry entry = {sections[i].id, 0, sections[i].size};
    memcpy(cursor, &entry, sizeof(entry));
    cursor += sizeof(entry);
  }
  for (uint16_t i = 0; i < count; i++) {
    memcpy(cursor, sections[i].data, sections[i].size);
    cursor += sections[i].size;
  }
  const uint32_t payloadSize = static_cast<uint32_t>(size - sizeof(Header));
  const Header header = {MAGIC, VERSION, count, build, sequence, payloadSize,
                         crc32(out + sizeof(Header), payloadSize)};
  memcpy(out, &header, sizeof(header));
  return size;
}

// The CRC of the sections alone, to skip writing a state that hasn't changed.
inline uint32_t contentCrc(const Section *sections, uint16_t count) {
  uint32_t crc = 0;
  for (uint16_t i = 0; i < count; i++) {
    const Entry entry = {sections[i].id, 0, sections[i].size};
    crc = crc32(reinterpret_cast<const uint8_t *>(&entry), sizeof(entry), crc);
    crc = crc32(static_cast<const uint8_t *>(sections[i].data), sections[i].size, crc);
  }
  return crc;
}

// Checks a header read from the start of a file of `fileSize` bytes.
inline bool headerValid(const Header &header, size_t fileSize, uint32_t build) {
  return header.magic == MAGIC && header.version == VERSION && header.build == build &&
         header.sections <= MAX_SECTIONS && fileSize == sizeof(Header) + header.payloadSize &&
         header.payloadSize >= header.sections * sizeof(Entry);
}

// Checks a whole file image: header, section table and CRC.
inline bool valid(const uint8_t *file, size_t size, uint32_t build, Header *out = nullptr) {
  if (size < sizeof(Header)) return false;
  Header header;
  memcpy(&header, file, sizeof(header));
  if (!headerValid(header, size, build) ||
      crc32(file + sizeof(Header), header.payloadSize) != header.payloadCrc) return false;
  uint64_t total = header.sections * sizeof(Entry);
  for (uint16_t i = 0; i < header.sections; i++) {
    Entry entry;
    memcpy(&entry, file + sizeof(Header) + i * sizeof(Entry), sizeof(entry));
    total += entry.size;
  }
  if (total != header.payloadSize) return false;
  if (out) *out = header;
  return true;
}

// Copies section `id` into `out` when the file holds it with exactly `size` bytes.
inline bool read(const uint8_t *file, uint16_t id, void *out, uint32_t size) {
  Header header;
  memcpy(&header, file, sizeof(header));
  size_t offset = sizeof(Header) + header.sections * sizeof(Entry);
  for (uint16_t i = 0; i < header.sections; i++) {
    Entry entry;
    memcpy(&entry, file + sizeof(Header) + i * sizeof(Entry), sizeof(entry));
    if (entry.id == id) {
      if (entry.size != size) return false;
      memcpy(out, file + offset, size);
      return true;
    }
    offset += entry.size;
  }
  return false;
}

// Which of two files to read: 0 (A), 1 (B) or -1 (neither is valid).
inline int newest(bool aValid, uint32_t aSequence, bool bValid, uint32_t bSequence) {
  if (aValid && bValid) return bSequence > aSequence ? 1 : 0;
  return aValid ? 0 : bValid ? 1 : -1;
}

// Which file to overwrite: the one not holding the newest state.
inline int target(int newestFile) { return newestFile == 0 ? 1 : 0; }
}
