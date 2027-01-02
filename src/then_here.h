// Then & Here (the Gazette): one flat digest per Israel day with up to four
// sections that rotate in the right column: the curated front page, Hebrew
// Wikipedia's "on this day" page, Knesset laws published on this date and a
// public-domain photo. The digest (tools/then_here_digest.py) ranks them in
// `order`; the device shows them by time of day and Confirm steps through them.
#pragma once

#include "hebrew_text.h"
#include "sport.h"

namespace ThenHere {
constexpr unsigned PHOTO_WIDTH = 384, PHOTO_HEIGHT = 232,
                   PHOTO_BYTES = PHOTO_WIDTH / 8 * PHOTO_HEIGHT;
// Text limits in characters; buffers hold two UTF-8 bytes per Hebrew letter.
constexpr unsigned HEADLINE_CHARS = 64, SUMMARY_CHARS = 210, DAY_CHARS = 15,
                   WIKI_LEAD_CHARS = 120, WIKI_ROW_CHARS = 90, LAW_LEAD_CHARS = 80,
                   LAW_ROW_CHARS = 64, CAPTION_CHARS = 120, CREDIT_CHARS = 40;
constexpr unsigned bytes(unsigned chars) { return chars * 2 + 1; }
constexpr unsigned HEADLINE = bytes(HEADLINE_CHARS), ROWS = 3;

enum class Section : uint8_t { Newspaper, Wikipedia, Knesset, Photo };
constexpr uint8_t SECTIONS = 4;
constexpr char CODES[] = "nwkp";  // `order` letters, in Section order.

struct Report {
  int64_t from = 0, until = 0;
  uint32_t edition = 0, photo = 0;
  uint8_t fallback = 0, knesset = 0;  // knesset: the lead law's Knesset, 0 before 1949.
  char order[SECTIONS + 1] = {};
  char day[bytes(DAY_CHARS)] = {};  // "2 בינואר", for the section kickers.
  char paper[32] = {}, headline[HEADLINE] = {}, subhead[HEADLINE] = {};
  char summary[bytes(SUMMARY_CHARS)] = {};
  int16_t wikiYear[ROWS + 1] = {};  // [0] is the lead.
  char wikiLead[bytes(WIKI_LEAD_CHARS)] = {}, wiki[ROWS][bytes(WIKI_ROW_CHARS)] = {};
  int16_t lawYear[ROWS + 1] = {};
  char lawLead[bytes(LAW_LEAD_CHARS)] = {}, law[ROWS][bytes(LAW_ROW_CHARS)] = {};
  char caption[bytes(CAPTION_CHARS)] = {}, credit[bytes(CREDIT_CHARS)] = {};
};
static_assert(sizeof(Report) <= 2560, "Then & Here report exceeds its NVS and RAM budget");

inline bool drawable(const char *text, unsigned limit = HEADLINE_CHARS) {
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
inline bool textValid(const char (&text)[N], bool optional = false,
                      unsigned limit = HEADLINE_CHARS) {
  return Sport::terminated(text) && (optional && !text[0] ? true : drawable(text, limit));
}

// A row's year goes with its text: both set or both empty.
template <size_t N>
inline bool rowValid(int16_t year, const char (&text)[N], unsigned limit) {
  return text[0] ? year >= 1 && year <= 2099 && textValid(text, false, limit)
                 : !year && Sport::terminated(text);
}

inline bool valid(const Report &r) {
  if (r.fallback > 1 || r.from < 1577836800 || r.until > 4102444800LL || r.from >= r.until ||
      r.until - r.from < 23 * 3600 || r.until - r.from > 25 * 3600 || r.knesset > 40 ||
      !Sport::terminated(r.order)) return false;
  for (const char *c = r.order; *c; ++c)
    if (!strchr(CODES, *c) || strchr(c + 1, *c)) return false;
  if (r.edition) {
    const unsigned year = r.edition / 10000, month = r.edition / 100 % 100, day = r.edition % 100;
    constexpr unsigned lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year < 1948 || year > 2099 || !month || month > 12 || !day ||
        day > lengths[month - 1] + (month == 2 && Sport::leapYear(year)) ||
        !textValid(r.paper) || !textValid(r.headline)) return false;
  } else if (r.fallback || r.paper[0] || r.headline[0] || r.subhead[0] || r.summary[0]) {
    return false;
  }
  if (!textValid(r.day, true, DAY_CHARS) || !textValid(r.subhead, true) ||
      !textValid(r.summary, true, SUMMARY_CHARS) ||
      !rowValid(r.wikiYear[0], r.wikiLead, WIKI_LEAD_CHARS) ||
      !rowValid(r.lawYear[0], r.lawLead, LAW_LEAD_CHARS) ||
      !textValid(r.caption, !r.photo, CAPTION_CHARS) || !textValid(r.credit, true, CREDIT_CHARS))
    return false;
  for (unsigned i = 0; i < ROWS; ++i)
    if (!rowValid(r.wikiYear[i + 1], r.wiki[i], WIKI_ROW_CHARS) ||
        !rowValid(r.lawYear[i + 1], r.law[i], LAW_ROW_CHARS)) return false;
  return true;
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

inline bool readInt(const char *json, const char *key, int64_t low, int64_t high, int64_t &out) {
  out = 0;
  if (!Sport::findValue(json, key)) return true;
  return Sport::intValue(json, key, out) && out >= low && out <= high;
}

// Reads one numbered row: `<prefix><i>_y` and `<prefix><i>`.
template <size_t N>
inline bool readRow(const char *json, char prefix, unsigned i, int16_t &year, char (&text)[N]) {
  char key[8], yearKey[8];
  snprintf(key, sizeof(key), "%c%u", prefix, i);
  snprintf(yearKey, sizeof(yearKey), "%c%u_y", prefix, i);
  int64_t value;
  if (!readInt(json, yearKey, 0, 2099, value) || !readText(json, key, text)) return false;
  year = static_cast<int16_t>(value);
  return true;
}

// Parses into `out` in place (the report is too large for the refresh
// worker's stack), so pass scratch storage: on failure `out` is unspecified.
// Older digests without sections parse as a newspaper-only edition.
inline bool parse(const char *json, Report &out) {
  memset(static_cast<void *>(&out), 0, sizeof(out));  // No stack temporary.
  int64_t version, edition, photo, fallback, knesset;
  if (!Sport::intValue(json, "v", version) || version != 1 ||
      !Sport::intValue(json, "from", out.from) || !Sport::intValue(json, "until", out.until) ||
      !Sport::intValue(json, "edition", edition) || edition < 0 || edition > 20991231 ||
      !readInt(json, "photo", 0, UINT32_MAX, photo) ||
      !readInt(json, "fallback", 0, 1, fallback) || !readInt(json, "k0_n", 0, 40, knesset) ||
      !readText(json, "order", out.order) || !readText(json, "day", out.day) ||
      !readText(json, "paper", out.paper) || !readText(json, "headline", out.headline) ||
      !readText(json, "subhead", out.subhead) || !readText(json, "summary", out.summary) ||
      !readText(json, "p_cap", out.caption) || !readText(json, "p_credit", out.credit))
    return false;
  for (unsigned i = 0; i <= ROWS; ++i) {
    const bool ok = i ? readRow(json, 'w', i, out.wikiYear[i], out.wiki[i - 1]) &&
                            readRow(json, 'k', i, out.lawYear[i], out.law[i - 1])
                      : readRow(json, 'w', 0, out.wikiYear[0], out.wikiLead) &&
                            readRow(json, 'k', 0, out.lawYear[0], out.lawLead);
    if (!ok) return false;
  }
  out.edition = static_cast<uint32_t>(edition);
  out.photo = static_cast<uint32_t>(photo);
  out.fallback = static_cast<uint8_t>(fallback);
  out.knesset = static_cast<uint8_t>(knesset);
  if (!out.order[0] && edition) strcpy(out.order, "n");
  return valid(out);
}

inline bool current(const Report &r, int64_t now) {
  return r.from > 0 && now >= r.from && now < r.until;
}

// On existing network wakes, upgrade legacy editions and recheck current
// editions alongside Sport so same-day Pages updates can reach the device.
inline bool needsRefresh(const Report &r, int64_t now, bool sportDue) {
  return sportDue || !current(r, now) || !r.day[0];
}

inline bool has(const Report &r, Section section, bool photoReady) {
  switch (section) {
    case Section::Newspaper: return r.edition != 0;
    case Section::Wikipedia: return r.wikiLead[0] != 0;
    case Section::Knesset: return r.lawLead[0] != 0;
    default: return r.photo && photoReady;
  }
}

// The day's drawable sections in the digest's order. A photo whose bitmap is
// not loaded is left out rather than shown as an empty frame.
inline uint8_t sections(const Report &r, bool photoReady, Section (&out)[SECTIONS]) {
  uint8_t count = 0;
  for (const char *c = r.order; *c && count < SECTIONS; ++c) {
    const auto section = static_cast<Section>(strchr(CODES, *c) - CODES);
    if (has(r, section, photoReady)) out[count++] = section;
  }
  return count;
}

// Which section the time of day shows: the day from 06:00 to 22:00 is split
// into equal parts, one per section; the night keeps the first and last.
inline uint8_t slot(int minuteOfDay, uint8_t count) {
  if (count < 2) return 0;
  const int start = 6 * 60, length = 16 * 60;
  const int at = minuteOfDay < start ? 0 : minuteOfDay - start;
  return at >= length ? count - 1 : static_cast<uint8_t>(at * count / length);
}

// "שנה", "5 שנים" or "75 שנה": Hebrew counts up to ten take the plural.
inline void yearsText(int years, char (&out)[16]) {
  if (years == 1) snprintf(out, sizeof(out), "שנה");
  else snprintf(out, sizeof(out), years >= 2 && years <= 10 ? "%d שנים" : "%d שנה", years);
}

inline uint32_t photoId(const uint8_t *bytes) {
  uint32_t hash = 2166136261U;
  for (unsigned i = 0; i < PHOTO_BYTES; ++i) hash = (hash ^ bytes[i]) * 16777619U;
  return hash;
}
}
