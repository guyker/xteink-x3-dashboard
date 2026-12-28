#pragma once
#include <stddef.h>
#include <stdint.h>

// Hebrew text for the HebrewSans font (src/hebrew_font.h), whose letters sit at
// single-byte codes: alef..tav (U+05D0..U+05EA) at 0x80..0x9A, geresh at 0x9B and
// gershayim at 0x9C.
namespace Hebrew {

constexpr uint8_t FIRST_LETTER = 0x80, GERESH = 0x9B, GERSHAYIM = 0x9C;

inline bool isLetter(uint8_t code) { return code >= FIRST_LETTER && code <= GERSHAYIM; }

// Left-to-right runs (digits and Latin letters) keep their order inside
// right-to-left text.
inline bool isLtr(uint8_t c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

// Separators that stay inside an LTR run when LTR characters are on both sides:
// "20:00", "1,000", "3-1", "Real Madrid".
inline bool joinsLtr(uint8_t c) {
  return c == ' ' || c == '.' || c == ',' || c == ':' || c == '/' || c == '-';
}

// Converts UTF-8 Hebrew text into font codes in visual (left-to-right drawing)
// order: the logical text is reversed, digit and Latin runs keep their order and
// parentheses are mirrored. Vowel points and cantillation marks are dropped and a
// maqaf becomes '-'. Returns false, leaving `out` empty, if the text has other
// characters, contains no Hebrew letter or does not fit.
inline bool toVisual(const char *utf8, char *out, size_t size) {
  if (!size) return false;
  out[0] = '\0';
  uint8_t logical[64];
  size_t length = 0;
  bool hebrew = false;
  for (const uint8_t *p = reinterpret_cast<const uint8_t *>(utf8); *p;) {
    uint32_t cp;
    if (*p < 0x80) {
      cp = *p++;
    } else if ((*p & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
      cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F);
      p += 2;
    } else {
      return false;  // Hebrew is two bytes in UTF-8; anything longer is unsupported.
    }
    uint8_t code;
    if (cp >= 0x20 && cp < 0x7F) code = static_cast<uint8_t>(cp);
    else if (cp >= 0x05D0 && cp <= 0x05EA) code = static_cast<uint8_t>(FIRST_LETTER + cp - 0x05D0);
    else if (cp == 0x05F3) code = GERESH;
    else if (cp == 0x05F4) code = GERSHAYIM;
    else if (cp == 0x05BE) code = '-';
    else if (cp >= 0x0591 && cp <= 0x05C7) continue;  // points and accents
    else return false;
    if (length >= sizeof(logical) || length + 1 >= size) return false;
    hebrew = hebrew || isLetter(code);
    logical[length++] = code;
  }
  while (length && logical[length - 1] == ' ') length--;
  if (!hebrew) return false;
  for (size_t i = 0; i < length; i++) {
    uint8_t c = logical[length - 1 - i];
    if (c == '(') c = ')';
    else if (c == ')') c = '(';
    out[i] = static_cast<char>(c);
  }
  out[length] = '\0';
  for (size_t i = 0; i < length;) {  // Restore the order inside LTR runs.
    if (!isLtr(static_cast<uint8_t>(out[i]))) {
      i++;
      continue;
    }
    size_t end = i;
    for (;;) {
      while (end < length && isLtr(static_cast<uint8_t>(out[end]))) end++;
      size_t next = end;
      while (next < length && joinsLtr(static_cast<uint8_t>(out[next]))) next++;
      if (next == end || next >= length || !isLtr(static_cast<uint8_t>(out[next]))) break;
      end = next;
    }
    for (size_t a = i, b = end - 1; a < b; a++, b--) {
      const char t = out[a];
      out[a] = out[b];
      out[b] = t;
    }
    i = end;
  }
  return true;
}

}  // namespace Hebrew
