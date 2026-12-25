#include <cassert>
#include <cstring>
#include "../src/hebrew_text.h"

using namespace Hebrew;

static char code(const char *letter) {  // single Hebrew letter -> font code
  char out[4];
  assert(toVisual(letter, out, sizeof(out)) && strlen(out) == 1);
  return out[0];
}

int main() {
  assert(static_cast<uint8_t>(code("א")) == 0x80);
  assert(static_cast<uint8_t>(code("ת")) == 0x9A);
  assert(static_cast<uint8_t>(code("׳")) == GERESH);
  assert(static_cast<uint8_t>(code("״")) == GERSHAYIM);

  // Visual order is the reverse of logical order.
  char out[40];
  assert(toVisual("חנוכה: א׳ נר", out, sizeof(out)));
  const char expected[] = {code("ר"), code("נ"), ' ', static_cast<char>(GERESH), code("א"),
                           ' ', ':', code("ה"), code("כ"), code("ו"), code("נ"), code("ח"), 0};
  assert(!strcmp(out, expected));

  // Parentheses are mirrored; digit runs keep their order.
  assert(toVisual("סוכות (5787)", out, sizeof(out)));
  assert(!strncmp(out, "(5787) ", 7));
  assert(static_cast<uint8_t>(out[7]) == static_cast<uint8_t>(code("ת")));

  // Points are dropped, a maqaf becomes a hyphen.
  char pointed[40];
  assert(toVisual("בְּטֵבֵת", pointed, sizeof(pointed)));
  assert(toVisual("בטבת", out, sizeof(out)) && !strcmp(out, pointed));
  assert(toVisual("ערב־פסח", out, sizeof(out)) && strchr(out, '-'));

  // Unsupported or non-Hebrew text is rejected.
  assert(!toVisual("Chanukah", out, sizeof(out)) && out[0] == '\0');
  assert(!toVisual("שלום \xF0\x9F\x95\x8E", out, sizeof(out)));
  assert(!toVisual("Ünïcode", out, sizeof(out)));
  assert(!toVisual("שלום עולם", out, 5));
  return 0;
}
