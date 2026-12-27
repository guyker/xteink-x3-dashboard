#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sport.h"

// Small, fixed-size copy of the Trends digest; retained across deep sleep.
// The digest is version 1. Each region has up to three supported Google
// searches (traffic, start time and a guessed category) and the top search's
// lead news headline. Only the first search and its traffic are required, so
// older digests still parse. One eligible Bluesky trend is parsed and kept,
// but not drawn.
namespace Trends {
constexpr size_t SEARCH = 80, TOPIC = 80, DESCRIPTION = 200, CATEGORY = 16;
constexpr size_t NEWS = 160, SOURCE = 40, SEARCHES = 3;
constexpr int64_t STALE_AFTER_S = 3 * 3600;

// Guessed by tools/trends_digest.py from keywords and news sources.
enum class Kind : uint8_t { None, Sport, Screen, Weather, Transit };

struct Search {
  char title[SEARCH] = {};
  uint32_t traffic = 0;
  int64_t started = 0;
  Kind kind = Kind::None;
};

struct Region {
  Search searches[SEARCHES];
  char news[NEWS] = {}, source[SOURCE] = {};
};

struct Report {
  int64_t generated = 0;
  int64_t fetchedAt = 0;
  Region us, il;
  char topic[TOPIC] = {};
  char description[DESCRIPTION] = {}, category[CATEGORY] = {};
  uint8_t available = 0;
};

inline bool terminated(const char *text, size_t size) {
  return memchr(text, '\0', size) != nullptr;
}

inline bool valid(const Region &region) {
  for (const Search &search : region.searches)
    if (!terminated(search.title, sizeof(search.title)) || search.kind > Kind::Transit)
      return false;
  return terminated(region.news, sizeof(region.news)) &&
         terminated(region.source, sizeof(region.source));
}

inline bool valid(const Report &report) {
  return report.available <= 1 && valid(report.us) && valid(report.il) &&
         terminated(report.topic, sizeof(report.topic)) &&
         terminated(report.description, sizeof(report.description)) &&
         terminated(report.category, sizeof(report.category));
}

inline bool trafficValue(const char *json, const char *key, uint32_t &out) {
  int64_t traffic = 0;
  if (!Sport::intValue(json, key, traffic) || traffic < 0 || traffic > UINT32_MAX)
    return false;
  out = static_cast<uint32_t>(traffic);
  return true;
}

inline Kind kindOf(const char *name) {
  if (!strcmp(name, "sport")) return Kind::Sport;
  if (!strcmp(name, "screen")) return Kind::Screen;
  if (!strcmp(name, "weather")) return Kind::Weather;
  if (!strcmp(name, "transit")) return Kind::Transit;
  return Kind::None;
}

// Keys are "<prefix>", "<prefix>2" and "<prefix>3", each with "_traffic",
// "_started" and "_kind"; the region's headline is "<prefix>_news"/"_source".
inline bool parseRegion(const char *json, const char *prefix, Region &region) {
  char key[24];
  for (size_t i = 0; i < SEARCHES; i++) {
    Search &search = region.searches[i];
    char base[8];
    if (i == 0) snprintf(base, sizeof(base), "%s", prefix);
    else snprintf(base, sizeof(base), "%s%u", prefix, static_cast<unsigned>(i + 1));
    snprintf(key, sizeof(key), "%s_traffic", base);
    const bool present = Sport::stringValue(json, base, search.title, sizeof(search.title)) &&
                         trafficValue(json, key, search.traffic);
    if (!present) {
      if (i == 0) return false;
      search = Search{};
      continue;
    }
    int64_t started = 0;
    snprintf(key, sizeof(key), "%s_started", base);
    if (Sport::intValue(json, key, started) && started > 0) search.started = started;
    char kind[16];
    snprintf(key, sizeof(key), "%s_kind", base);
    if (Sport::stringValue(json, key, kind, sizeof(kind))) search.kind = kindOf(kind);
  }
  snprintf(key, sizeof(key), "%s_news", prefix);
  char source[24];
  snprintf(source, sizeof(source), "%s_source", prefix);
  if (!Sport::stringValue(json, key, region.news, sizeof(region.news)) ||
      !Sport::stringValue(json, source, region.source, sizeof(region.source))) {
    region.news[0] = '\0';
    region.source[0] = '\0';
  }
  return true;
}

inline bool parse(const char *json, Report &report) {
  int64_t version = 0, generated = 0;
  Report parsed = {};
  if (!Sport::intValue(json, "v", version) || version != 1 ||
      !Sport::intValue(json, "generated", generated) || generated <= 0)
    return false;
  if (!parseRegion(json, "us", parsed.us) || !parseRegion(json, "il", parsed.il) ||
      !Sport::stringValue(json, "topic", parsed.topic, sizeof(parsed.topic)) ||
      !Sport::stringValue(json, "description", parsed.description, sizeof(parsed.description)) ||
      !Sport::stringValue(json, "category", parsed.category, sizeof(parsed.category)))
    return false;
  parsed.generated = generated;
  parsed.available = 1;
  report = parsed;
  return true;
}
inline bool stale(int64_t now, const Report &report) {
  const int64_t dataTime = report.generated > 0 && report.generated < report.fetchedAt ?
      report.generated : report.fetchedAt;
  return dataTime <= 0 || now - dataTime > STALE_AFTER_S;
}

inline void problemText(Sport::Problem problem, const char *&headline, const char *&hint) {
  switch (problem) {
    case Sport::Problem::NoNetwork:
      headline = "No network: trends not loaded";
      hint = "Retried with the next weather update.";
      return;
    case Sport::Problem::NotFound:
      headline = "Trends feed not found (HTTP 404)";
      hint = "Check that GitHub Pages publishes trends.json.";
      return;
    case Sport::Problem::Unavailable:
      headline = "Trends feed unavailable";
      hint = "Retried with the next weather update.";
      return;
    case Sport::Problem::BadData:
      headline = "Trends feed could not be read";
      hint = "Retried with the next weather update.";
      return;
    default:
      headline = "Trends not loaded yet";
      hint = "It is fetched with the weather, about once an hour.";
  }
}
}  // namespace Trends
