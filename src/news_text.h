#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace NewsText {
inline bool cdataBounds(const char *text, size_t length, size_t &start,
                        size_t &end) {
  if (length < 12 || memcmp(text, "<![CDATA[", 9) != 0 ||
      memcmp(text + length - 3, "]]>", 3) != 0) return false;
  start = 9;
  end = length - 3;
  return true;
}

inline bool xmlEntity(const char *text, size_t length, uint32_t &value,
                      size_t &consumed) {
  if (length < 3 || text[0] != '&') return false;
  const char *names[] = {"&amp;", "&lt;", "&gt;", "&quot;", "&apos;"};
  const uint32_t values[] = {'&', '<', '>', '"', '\''};
  for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
    const size_t size = strlen(names[i]);
    if (length >= size && memcmp(text, names[i], size) == 0) {
      value = values[i];
      consumed = size;
      return true;
    }
  }
  if (text[1] != '#') return false;
  size_t i = 2;
  unsigned base = 10;
  if (i < length && (text[i] == 'x' || text[i] == 'X')) {
    base = 16;
    i++;
  }
  const size_t start = i;
  uint32_t number = 0;
  while (i < length && text[i] != ';') {
    const char c = text[i];
    unsigned digit;
    if (c >= '0' && c <= '9') digit = c - '0';
    else if (base == 16 && c >= 'a' && c <= 'f') digit = c - 'a' + 10;
    else if (base == 16 && c >= 'A' && c <= 'F') digit = c - 'A' + 10;
    else return false;
    if (number > (0x10FFFF - digit) / base) return false;
    number = number * base + digit;
    i++;
  }
  if (i == start || i >= length || number == 0 ||
      (number >= 0xD800 && number <= 0xDFFF)) return false;
  value = number;
  consumed = i + 1;
  return true;
}

inline size_t plainText(const char *text, char *output, size_t capacity) {
  if (capacity == 0) return 0;
  const size_t length = strlen(text);
  size_t used = 0;
  bool pendingSpace = false;
  for (size_t i = 0; text[i];) {
    if (text[i] == '<') {
      const char *end = strchr(text + i, '>');
      if (!end) break;
      i = static_cast<size_t>(end - text) + 1;
      pendingSpace = used > 0;
      continue;
    }
    uint32_t value = 0;
    size_t consumed = 0;
    if (strncmp(text + i, "&nbsp;", 6) == 0) {
      value = ' ';
      consumed = 6;
    } else if (text[i] == '&') {
      xmlEntity(text + i, length - i, value, consumed);
    }
    if (consumed == 0) {
      const unsigned char c = static_cast<unsigned char>(text[i]);
      if (c <= 32) {
        pendingSpace = used > 0;
        i++;
        continue;
      }
      size_t bytes = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 :
                     (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
      size_t available = length - i;
      if (bytes > available) break;
      if (used + (pendingSpace ? 1 : 0) + bytes >= capacity) break;
      if (pendingSpace) output[used++] = ' ';
      pendingSpace = false;
      memcpy(output + used, text + i, bytes);
      used += bytes;
      i += bytes;
      continue;
    }
    i += consumed;
    if (value <= 32 || value == 160) {
      pendingSpace = used > 0;
      continue;
    }
    char encoded[4];
    size_t bytes;
    if (value < 0x80) {
      encoded[0] = static_cast<char>(value); bytes = 1;
    } else if (value < 0x800) {
      encoded[0] = static_cast<char>(0xC0 | (value >> 6));
      encoded[1] = static_cast<char>(0x80 | (value & 0x3F)); bytes = 2;
    } else if (value < 0x10000) {
      encoded[0] = static_cast<char>(0xE0 | (value >> 12));
      encoded[1] = static_cast<char>(0x80 | ((value >> 6) & 0x3F));
      encoded[2] = static_cast<char>(0x80 | (value & 0x3F)); bytes = 3;
    } else {
      encoded[0] = static_cast<char>(0xF0 | (value >> 18));
      encoded[1] = static_cast<char>(0x80 | ((value >> 12) & 0x3F));
      encoded[2] = static_cast<char>(0x80 | ((value >> 6) & 0x3F));
      encoded[3] = static_cast<char>(0x80 | (value & 0x3F)); bytes = 4;
    }
    if (used + (pendingSpace ? 1 : 0) + bytes >= capacity) break;
    if (pendingSpace) output[used++] = ' ';
    pendingSpace = false;
    memcpy(output + used, encoded, bytes);
    used += bytes;
  }
  output[used] = '\0';
  return used;
}

inline bool isAsciiWord(uint16_t c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         (c >= '0' && c <= '9');
}

inline bool isDigit(uint16_t c) { return c >= '0' && c <= '9'; }

inline bool isControl(uint16_t c) {
  return c == 0x200E || c == 0x200F || (c >= 0x202A && c <= 0x202E) ||
         (c >= 0x2066 && c <= 0x2069);
}

inline bool isCombiningMark(uint16_t c) {
  return c >= 0x0591 && c <= 0x05C7 && c != 0x05BE && c != 0x05C0 &&
         c != 0x05C3 && c != 0x05C6;
}

// Logical LTR segments are painted from left to right inside the RTL line.
inline size_t ltrRunEnd(const uint16_t *text, size_t start, size_t end) {
  size_t i = start;
  if (i < end && (text[i] == '+' || text[i] == '-') && i + 1 < end &&
      isDigit(text[i + 1])) i++;
  if (i >= end || !isAsciiWord(text[i])) return start;
  i++;
  while (i < end) {
    if (isAsciiWord(text[i])) {
      i++;
    } else if ((text[i] == '.' || text[i] == ',' || text[i] == ':' ||
                text[i] == '/' || text[i] == '-' || text[i] == '\'' ||
                text[i] == ' ') &&
               i + 1 < end && isAsciiWord(text[i - 1]) &&
               isAsciiWord(text[i + 1])) {
      i++;
    } else if (text[i] == '%' && isDigit(text[i - 1])) {
      i++;
    } else {
      break;
    }
  }
  return i;
}

inline uint16_t displayPunctuation(uint16_t c) {
  switch (c) {
    case '(': return ')';
    case ')': return '(';
    case '[': return ']';
    case ']': return '[';
    case '{': return '}';
    case '}': return '{';
    case 0x05BE: case 0x2013: case 0x2014: return '-';
    case 0x05F3: case 0x2018: case 0x2019: return '\'';
    case 0x05F4: case 0x201C: case 0x201D: return '"';
    case 0x2026: return '.';
    default: return c;
  }
}
}
