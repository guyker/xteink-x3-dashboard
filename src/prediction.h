#pragma once
#include "retained_value.h"
#include "sport.h"

namespace Prediction {
constexpr size_t TITLE = 80, LABEL = 24, ROWS = 4, POINTS = 9, TOPICS = 6;
constexpr uint16_t MISSING = UINT16_MAX;
constexpr uint16_t FULL_PRICE = 10000;
enum class Venue : uint8_t { None, Polymarket, Kalshi };
// Digest topic codes (tools/prediction_config.json); 0 is any other topic.
constexpr const char *TOPIC_LABELS[TOPICS] = {"HOT", "ISR", "GEO", "FED", "MKT", "AI"};
// Why a hot row was picked.
enum class Why : uint8_t { None, Move, Volume };

struct Quote {
  char title[TITLE] = {};
  // One-winner events: the leading outcome (whose price is bid/ask) and the
  // runner-up with its midpoint; empty for Yes/No questions.
  char out[LABEL] = {}, alt[LABEL] = {};
  uint16_t bid = 0, ask = 0, altPrice = 0;
  uint16_t history[POINTS] = {};
  uint32_t end = 0, volume = 0;  // volume: 24-hour, in dollars
  Venue venue = Venue::None;
  Why why = Why::None;
  uint8_t topic = 0, hasHistory = 0, isNew = 0;
};

struct Report {
  int64_t generated = 0, fetchedAt = 0;
  Quote rows[ROWS];
  // Rows before `mine` are from the configured topics; the rest are hot picks.
  uint8_t available = 0, mine = 0;
};
using Snapshot = RetainedValue::Snapshot<Report>;
static_assert(sizeof(Snapshot) <= 704, "Prediction RTC snapshot exceeds its budget");

inline unsigned midpoint(const Quote &quote) { return (quote.bid + quote.ask + 1u) / 2; }

template <size_t N> inline bool printable(const char (&text)[N]) {
  if (!Sport::terminated(text)) return false;
  for (const char *at = text; *at; ++at)
    if (static_cast<uint8_t>(*at) < 32 || static_cast<uint8_t>(*at) >= 127) return false;
  return true;
}

inline bool valid(const Report &report) {
  if (report.available > 1 || report.mine > ROWS) return false;
  if (report.available && (report.generated <= 0 || report.rows[0].venue == Venue::None))
    return false;
  for (const auto &row : report.rows) {
    if (!printable(row.title) || !printable(row.out) || !printable(row.alt) ||
        row.venue > Venue::Kalshi || row.topic >= TOPICS || row.hasHistory > 1 ||
        row.isNew > 1 ||
        row.why > Why::Volume || row.altPrice > FULL_PRICE || (row.alt[0] && !row.out[0]))
      return false;
    if (row.venue != Venue::None &&
        (!row.title[0] || !row.bid || row.bid > row.ask || row.ask >= FULL_PRICE ||
         row.ask - row.bid > 1000))
      return false;
    if (row.hasHistory) {
      size_t count = 0;
      for (uint16_t point : row.history) {
        if (point == MISSING) continue;
        if (point > FULL_PRICE) return false;
        count++;
      }
      if (count < 2) return false;
    }
  }
  return true;
}

inline bool integer(const char *json, const char *key, int64_t &value) {
  const char *at = Sport::findValue(json, key);
  if (!at) return false;
  char *end;
  value = strtoll(at, &end, 10);
  if (end == at) return false;
  while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') ++end;
  return *end == ',' || *end == '}';
}

inline bool rowInteger(const char *json, size_t row, const char *name, int64_t low,
                       int64_t high, int64_t &value) {
  char key[16];
  snprintf(key, sizeof(key), "m%u_%s", static_cast<unsigned>(row), name);
  return integer(json, key, value) && value >= low && value <= high;
}

// An optional row field: true when absent (value unchanged) or in range.
inline bool optionalInteger(const char *json, size_t row, const char *name, int64_t low,
                            int64_t high, int64_t &value) {
  char key[16];
  snprintf(key, sizeof(key), "m%u_%s", static_cast<unsigned>(row), name);
  return !Sport::findValue(json, key) || rowInteger(json, row, name, low, high, value);
}

template <size_t N>
inline bool optionalString(const char *json, size_t row, const char *name, char (&out)[N]) {
  char key[16];
  snprintf(key, sizeof(key), "m%u_%s", static_cast<unsigned>(row), name);
  return !Sport::findValue(json, key) || Sport::stringValue(json, key, out, N);
}

inline bool hexPoints(const char *text, uint16_t *points, size_t count) {
  if (strlen(text) != count * 4) return false;
  for (size_t i = 0; i < count; i++) {
    uint16_t value = 0;
    for (size_t j = 0; j < 4; j++) {
      const char c = text[4 * i + j];
      if (c >= '0' && c <= '9') value = (value << 4) | (c - '0');
      else if (c >= 'a' && c <= 'f') value = (value << 4) | (c - 'a' + 10);
      else return false;
    }
    points[i] = value;
  }
  return true;
}

// Version 2: up to four rows with topic, end time and a nine-point history
// each, and optionally the 24-hour dollar volume, why a hot row was picked,
// whether it is newly listed and a one-winner event's leading and runner-up
// outcomes. Version 1 (four rows, featured-contract history) still parses,
// with only titles and quotes.
inline bool parse(const char *json, Report &report) {
  Report parsed = {};
  int64_t version, mine = 0;
  if (!integer(json, "v", version) || (version != 1 && version != 2) ||
      !integer(json, "generated", parsed.generated))
    return false;
  if (version == 2 && (!integer(json, "mine", mine) || mine < 0 ||
                       mine > static_cast<int64_t>(ROWS)))
    return false;
  parsed.mine = static_cast<uint8_t>(mine);
  for (size_t i = 0; i < ROWS; i++) {
    auto &row = parsed.rows[i];
    char key[16];
    snprintf(key, sizeof(key), "m%u_title", static_cast<unsigned>(i));
    if (!Sport::findValue(json, key)) continue;
    if (!Sport::stringValue(json, key, row.title, sizeof(row.title))) return false;
    int64_t venue, bid, ask, topic = 0, end = 0, volume = 0, why = 0, altPrice = 0, isNew = 0;
    if (!rowInteger(json, i, "venue", 1, 2, venue) ||
        !rowInteger(json, i, "bid", 0, FULL_PRICE, bid) ||
        !rowInteger(json, i, "ask", 0, FULL_PRICE, ask))
      return false;
    if (version == 2) {
      if (!rowInteger(json, i, "topic", 0, TOPICS - 1, topic) ||
          !rowInteger(json, i, "end", 0, UINT32_MAX, end) ||
          !optionalInteger(json, i, "vol", 0, UINT32_MAX, volume) ||
          !optionalInteger(json, i, "why", 0, static_cast<int64_t>(Why::Volume), why) ||
          !optionalInteger(json, i, "altp", 0, FULL_PRICE, altPrice) ||
          !optionalInteger(json, i, "new", 0, 1, isNew) ||
          !optionalString(json, i, "out", row.out) || !optionalString(json, i, "alt", row.alt))
        return false;
      snprintf(key, sizeof(key), "m%u_hist", static_cast<unsigned>(i));
      if (Sport::findValue(json, key)) {
        char text[POINTS * 4 + 2];
        if (!Sport::stringValue(json, key, text, sizeof(text)) ||
            !hexPoints(text, row.history, POINTS))
          return false;
        row.hasHistory = 1;
      }
    }
    row.venue = static_cast<Venue>(venue);
    row.bid = static_cast<uint16_t>(bid);
    row.ask = static_cast<uint16_t>(ask);
    row.altPrice = static_cast<uint16_t>(altPrice);
    row.topic = static_cast<uint8_t>(topic);
    row.end = static_cast<uint32_t>(end);
    row.volume = static_cast<uint32_t>(volume);
    row.why = static_cast<Why>(why);
    row.isNew = static_cast<uint8_t>(isNew);
  }
  parsed.available = 1;
  if (!valid(parsed)) return false;
  report = parsed;
  return true;
}
}  // namespace Prediction
