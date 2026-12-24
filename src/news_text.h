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
