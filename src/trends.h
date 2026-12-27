#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sport.h"

// Small, fixed-size copy of the Trends digest; retained across deep sleep.
// The digest is version 1. Each region has up to three supported Google
// searches (traffic, start time and a guessed category) and the top search's
// lead news headline. History fields come from the digest's previous runs:
// each search's mark (new today, up or down) and whether it also trends in the
// other region; each region's #1 start time, earlier #1s and 24-hour kind
// tally. Only the first search and its traffic are required, so older digests
// still parse. One eligible Bluesky trend is parsed and kept, but not drawn.
namespace Trends {
// Sized to what the screen can show; RTC memory holds this report and every
// other retained snapshot (8 KB in all). tools/trends_digest.py uses the same limits.
constexpr size_t SEARCH = 64, TOPIC = 80, DESCRIPTION = 200, CATEGORY = 16;
constexpr size_t NEWS = 112, SOURCE = 32, SEARCHES = 3;
constexpr size_t EARLIER_TEXT = 112, EARLIER_TITLE = 32, EARLIER_MAX = 3, KINDS = 4;
constexpr int64_t STALE_AFTER_S = 3 * 3600;

// Guessed by tools/trends_digest.py from keywords and news sources.
enum class Kind : uint8_t { None, Sport, Screen, Weather, Transit };
// New: first time in the region's top three today; Up/Down: rank since the
// previous hourly digest.
enum class Mark : uint8_t { None, New, Up, Down };

struct Search {
  char title[SEARCH] = {};
  uint32_t traffic = 0;
  uint32_t started = 0;  // Unix seconds; 32 bits keeps the RTC snapshot small.
  Kind kind = Kind::None;
  Mark mark = Mark::None;
  uint8_t both = 0;  // Also among the other region's top three.
};

struct Region {
  Search searches[SEARCHES];
  char news[NEWS] = {}, source[SOURCE] = {};
  uint32_t topSince = 0;  // Unix seconds the current #1 took the top spot; 0 if unknown.
  // "<unix> <title>|..." for up to three earlier #1s, oldest first.
  char earlier[EARLIER_TEXT] = {};
  uint8_t mix[KINDS] = {};  // Sport, Screen, Weather, Transit searches seen in 24 h.
};

struct Earlier {
  int64_t at = 0;
  char title[EARLIER_TITLE] = {};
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
    if (!terminated(search.title, sizeof(search.title)) || search.kind > Kind::Transit ||
        search.mark > Mark::Down || search.both > 1)
      return false;
  for (uint8_t count : region.mix)
    if (count > 99) return false;
  return terminated(region.news, sizeof(region.news)) &&
         terminated(region.source, sizeof(region.source)) &&
         terminated(region.earlier, sizeof(region.earlier));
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

inline Mark markOf(const char *name) {
  if (!strcmp(name, "new")) return Mark::New;
  if (!strcmp(name, "up")) return Mark::Up;
  if (!strcmp(name, "down")) return Mark::Down;
  return Mark::None;
}

// "5,2,1,0" in Kind order from Sport; anything malformed leaves all zero.
inline void parseMix(const char *text, uint8_t (&mix)[KINDS]) {
  uint8_t parsed[KINDS] = {};
  for (size_t i = 0; i < KINDS; i++) {
    char *end;
    const long value = strtol(text, &end, 10);
    if (end == text || (i + 1 < KINDS ? *end != ',' : *end != '\0')) return;
    parsed[i] = static_cast<uint8_t>(value < 0 ? 0 : value > 99 ? 99 : value);
    text = end + 1;
  }
  memcpy(mix, parsed, sizeof(parsed));
}

// Splits Region::earlier into entries; returns how many were read. A title is
// cut at a UTF-8 character boundary when it is longer than Earlier::title.
inline size_t earlierEntries(const char *text, Earlier *out, size_t max) {
  size_t count = 0;
  while (*text && count < max) {
    char *end;
    const long long at = strtoll(text, &end, 10);
    if (end == text || *end != ' ' || at <= 0) break;
    text = end + 1;
    const char *stop = strchr(text, '|');
    const size_t length = stop ? static_cast<size_t>(stop - text) : strlen(text);
    Earlier &entry = out[count];
    size_t n = length < sizeof(entry.title) - 1 ? length : sizeof(entry.title) - 1;
    while (n > 0 && n < length && (static_cast<uint8_t>(text[n]) & 0xC0) == 0x80) n--;
    memcpy(entry.title, text, n);
    entry.title[n] = '\0';
    entry.at = at;
    if (n) count++;
    if (!stop) break;
    text = stop + 1;
  }
  return count;
}

// Keys are "<prefix>", "<prefix>2" and "<prefix>3", each with "_traffic",
// "_started", "_kind", "_mark" and "_both"; the region's headline is
// "<prefix>_news"/"_source" and its history "_top_since", "_earlier" and "_mix".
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
    if (Sport::intValue(json, key, started) && started > 0 && started <= UINT32_MAX)
      search.started = static_cast<uint32_t>(started);
    char kind[16];
    snprintf(key, sizeof(key), "%s_kind", base);
    if (Sport::stringValue(json, key, kind, sizeof(kind))) search.kind = kindOf(kind);
    snprintf(key, sizeof(key), "%s_mark", base);
    if (Sport::stringValue(json, key, kind, sizeof(kind))) search.mark = markOf(kind);
    int64_t both = 0;
    snprintf(key, sizeof(key), "%s_both", base);
    if (Sport::intValue(json, key, both)) search.both = both == 1;
  }
  snprintf(key, sizeof(key), "%s_news", prefix);
  char source[24];
  snprintf(source, sizeof(source), "%s_source", prefix);
  if (!Sport::stringValue(json, key, region.news, sizeof(region.news)) ||
      !Sport::stringValue(json, source, region.source, sizeof(region.source))) {
    region.news[0] = '\0';
    region.source[0] = '\0';
  }
  int64_t topSince = 0;
  snprintf(key, sizeof(key), "%s_top_since", prefix);
  if (Sport::intValue(json, key, topSince) && topSince > 0 && topSince <= UINT32_MAX)
    region.topSince = static_cast<uint32_t>(topSince);
  snprintf(key, sizeof(key), "%s_earlier", prefix);
  if (!Sport::stringValue(json, key, region.earlier, sizeof(region.earlier)))
    region.earlier[0] = '\0';
  char mix[24];
  snprintf(key, sizeof(key), "%s_mix", prefix);
  if (Sport::stringValue(json, key, mix, sizeof(mix))) parseMix(mix, region.mix);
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
