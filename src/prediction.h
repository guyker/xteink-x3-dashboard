#pragma once
#include "retained_value.h"
#include "sport.h"

namespace Prediction {
constexpr size_t TITLE = 60, ROWS = 4, POINTS = 25;
constexpr uint16_t MISSING = UINT16_MAX;
constexpr uint16_t FULL_PRICE = 10000;
enum class Venue : uint8_t { None, Polymarket, Kalshi };

struct Quote {
  char title[TITLE] = {};
  uint16_t bid = 0, ask = 0;
  Venue venue = Venue::None;
};

struct Report {
  int64_t generated = 0, fetchedAt = 0;
  Quote rows[ROWS];
  uint16_t history[POINTS] = {};
  uint8_t available = 0, hasHistory = 0;
};
using Snapshot = RetainedValue::Snapshot<Report>;
static_assert(sizeof(Snapshot) <= 352, "Prediction RTC snapshot exceeds its budget");

inline bool valid(const Report &report) {
  if (report.available > 1 || report.hasHistory > 1) return false;
  if (report.available && (report.generated <= 0 || report.rows[0].venue != Venue::Polymarket))
    return false;
  for (const auto &row : report.rows) {
    if (!Sport::terminated(row.title) || row.venue > Venue::Kalshi) return false;
    if (row.venue != Venue::None &&
        (!row.title[0] || !row.bid || row.bid > row.ask || row.ask >= FULL_PRICE ||
         row.ask - row.bid > 1000))
      return false;
    for (const char *at = row.title; *at; ++at)
      if (static_cast<uint8_t>(*at) < 32 || static_cast<uint8_t>(*at) >= 127) return false;
  }
  size_t count = 0;
  if (report.hasHistory) {
    for (uint16_t point : report.history) {
      if (point == MISSING) continue;
      if (point > FULL_PRICE) return false;
      count++;
    }
    if (count < 2) return false;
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

inline bool parse(const char *json, Report &report) {
  Report parsed = {};
  int64_t version;
  if (!integer(json, "v", version) || version != 1 ||
      !integer(json, "generated", parsed.generated))
    return false;
  for (size_t i = 0; i < ROWS; i++) {
    auto &row = parsed.rows[i];
    char key[16];
    snprintf(key, sizeof(key), "m%u_title", static_cast<unsigned>(i));
    if (!Sport::findValue(json, key)) continue;
    if (!Sport::stringValue(json, key, row.title, sizeof(row.title))) return false;
    int64_t venue, bid, ask;
    snprintf(key, sizeof(key), "m%u_venue", static_cast<unsigned>(i));
    if (!integer(json, key, venue) || venue < 1 || venue > 2) return false;
    snprintf(key, sizeof(key), "m%u_bid", static_cast<unsigned>(i));
    if (!integer(json, key, bid) || bid < 0 || bid > FULL_PRICE) return false;
    snprintf(key, sizeof(key), "m%u_ask", static_cast<unsigned>(i));
    if (!integer(json, key, ask) || ask < 0 || ask > FULL_PRICE) return false;
    row.venue = static_cast<Venue>(venue);
    row.bid = static_cast<uint16_t>(bid);
    row.ask = static_cast<uint16_t>(ask);
  }
  if (Sport::findValue(json, "history")) {
    char text[POINTS * 4 + 2];
    if (!Sport::stringValue(json, "history", text, sizeof(text)) ||
        strlen(text) != POINTS * 4)
      return false;
    for (size_t i = 0; i < POINTS; i++) {
      uint16_t value = 0;
      for (size_t j = 0; j < 4; j++) {
        const char c = text[4 * i + j];
        if (c >= '0' && c <= '9') value = (value << 4) | (c - '0');
        else if (c >= 'a' && c <= 'f') value = (value << 4) | (c - 'a' + 10);
        else return false;
      }
      parsed.history[i] = value;
    }
    parsed.hasHistory = 1;
  }
  parsed.available = 1;
  if (!valid(parsed)) return false;
  report = parsed;
  return true;
}
}  // namespace Prediction
