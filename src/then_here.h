#pragma once

#include "hebrew_text.h"
#include "sport.h"

namespace ThenHere {
constexpr unsigned AD_WIDTH = 280, AD_HEIGHT = 320, AD_BYTES = AD_WIDTH / 8 * AD_HEIGHT;
constexpr unsigned HEADLINE = 130;
constexpr unsigned SUMMARY_CHARS = 210, SUMMARY = SUMMARY_CHARS * 2 + 1;

struct Edition {
  int64_t from = 0, until = 0;
  uint32_t edition = 0, ad = 0;
  uint8_t fallback = 0;
  char paper[32] = {}, headline[HEADLINE] = {}, subhead[HEADLINE] = {}, more[3][HEADLINE] = {};
};

struct Report : Edition {
  char summary[SUMMARY] = {};
};

inline bool drawable(const char *text, unsigned limit = 64) {
  unsigned word = 0, length = 0;
  bool letter = false;
  for (const auto *p = reinterpret_cast<const uint8_t *>(text); *p;) {
    if (++length > limit) return false;
    if (*p == ' ') word = 0;
    else if (++word > 13) return false;
    if (*p < 0x80) {
      if (!strchr(" 0123456789():-'.,", *p++)) return false;
    } else {
      if (*p++ != 0xD7 || !((*p >= 0x90 && *p <= 0xAA) || *p == 0xB3 || *p == 0xB4))
        return false;
      letter |= *p <= 0xAA;
      ++p;
    }
  }
  return letter;
}

template <size_t N>
inline bool textValid(const char (&text)[N], bool optional = false, unsigned limit = 64) {
  return Sport::terminated(text) && (optional && !text[0] ? true : drawable(text, limit));
}

inline bool valid(const Report &r) {
  if (r.fallback > 1 || r.from < 1577836800 || r.until > 4102444800LL || r.from >= r.until ||
      r.until - r.from < 23 * 3600 || r.until - r.from > 25 * 3600) return false;
  if (!r.edition)
    return !r.ad && !r.fallback && !r.paper[0] && !r.headline[0] && !r.subhead[0] &&
           !r.more[0][0] && !r.more[1][0] && !r.more[2][0] && !r.summary[0];
  const unsigned year = r.edition / 10000, month = r.edition / 100 % 100, day = r.edition % 100;
  constexpr unsigned lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (year < 1948 || year > 2099 || !month || month > 12 || !day ||
      day > lengths[month - 1] + (month == 2 && Sport::leapYear(year))) return false;
  return textValid(r.paper) && textValid(r.headline) && textValid(r.subhead, true) &&
         textValid(r.more[0], true) && textValid(r.more[1], true) && textValid(r.more[2], true) &&
         textValid(r.summary, true, SUMMARY_CHARS);
}

template <size_t N> inline bool readText(const char *json, const char *key, char (&out)[N]) {
  const char *at = Sport::findValue(json, key);
  if (!at) return true;
  while (*at == ' ') ++at;
  if (*at++ != '"') return false;
  const size_t n = strcspn(at, "\"\\");
  if (n >= N || at[n] != '"') return false;
  memcpy(out, at, n);
  out[n] = 0;
  return true;
}

inline bool parse(const char *json, Report &out) {
  Report r;
  int64_t version, edition, ad = 0, fallback = 0;
  if (!Sport::intValue(json, "v", version) || version != 1 ||
      !Sport::intValue(json, "from", r.from) || !Sport::intValue(json, "until", r.until) ||
      !Sport::intValue(json, "edition", edition) || edition < 0 || edition > 20991231 ||
      (Sport::findValue(json, "ad") && !Sport::intValue(json, "ad", ad)) ||
      (Sport::findValue(json, "fallback") && !Sport::intValue(json, "fallback", fallback)) ||
      ad < 0 || ad > UINT32_MAX || fallback < 0 || fallback > 1 ||
      !readText(json, "paper", r.paper) || !readText(json, "headline", r.headline) ||
      !readText(json, "subhead", r.subhead) || !readText(json, "more1", r.more[0]) ||
      !readText(json, "more2", r.more[1]) || !readText(json, "more3", r.more[2]) ||
      !readText(json, "summary", r.summary)) return false;
  r.edition = static_cast<uint32_t>(edition);
  r.ad = static_cast<uint32_t>(ad);
  r.fallback = static_cast<uint8_t>(fallback);
  if (!valid(r)) return false;
  out = r;
  return true;
}

inline bool current(const Report &r, int64_t now) {
  return r.from > 0 && now >= r.from && now < r.until;
}

inline uint32_t adId(const uint8_t *bytes) {
  uint32_t hash = 2166136261U;
  for (unsigned i = 0; i < AD_BYTES; ++i) hash = (hash ^ bytes[i]) * 16777619U;
  return hash;
}
}
