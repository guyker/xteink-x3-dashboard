#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "sport.h"

// Small, fixed-size copy of the Trends digest; retained across deep sleep.
// The digest is version 1 and contains up to two supported Google searches for
// each region and one eligible Bluesky trend (parsed and kept, but not drawn).
// The second searches are optional so an older digest still parses.
namespace Trends {
constexpr size_t SEARCH = 80, TOPIC = 80, DESCRIPTION = 200, CATEGORY = 16;
constexpr int64_t STALE_AFTER_S = 3 * 3600;

struct Report {
  int64_t generated = 0;
  int64_t fetchedAt = 0;
  uint32_t usTraffic = 0, ilTraffic = 0, us2Traffic = 0, il2Traffic = 0;
  char us[SEARCH] = {}, il[SEARCH] = {}, us2[SEARCH] = {}, il2[SEARCH] = {};
  char topic[TOPIC] = {};
  char description[DESCRIPTION] = {}, category[CATEGORY] = {};
  uint8_t available = 0;
};

inline bool terminated(const char *text, size_t size) {
  return memchr(text, '\0', size) != nullptr;
}

inline bool valid(const Report &report) {
  return report.available <= 1 && terminated(report.us, sizeof(report.us)) &&
         terminated(report.il, sizeof(report.il)) &&
         terminated(report.us2, sizeof(report.us2)) &&
         terminated(report.il2, sizeof(report.il2)) &&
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

// A missing or malformed second search leaves that entry empty.
inline void optionalSearch(const char *json, const char *key, const char *trafficKey,
                           char *out, size_t size, uint32_t &traffic) {
  if (!Sport::stringValue(json, key, out, size) || !trafficValue(json, trafficKey, traffic)) {
    out[0] = '\0';
    traffic = 0;
  }
}

inline bool parse(const char *json, Report &report) {
  int64_t version = 0, generated = 0;
  Report parsed = {};
  if (!Sport::intValue(json, "v", version) || version != 1 ||
      !Sport::intValue(json, "generated", generated) || generated <= 0)
    return false;
  if (!Sport::stringValue(json, "us", parsed.us, sizeof(parsed.us)) ||
      !Sport::stringValue(json, "il", parsed.il, sizeof(parsed.il)) ||
      !Sport::stringValue(json, "topic", parsed.topic, sizeof(parsed.topic)) ||
      !Sport::stringValue(json, "description", parsed.description, sizeof(parsed.description)) ||
      !Sport::stringValue(json, "category", parsed.category, sizeof(parsed.category)))
    return false;
  if (!trafficValue(json, "us_traffic", parsed.usTraffic) ||
      !trafficValue(json, "il_traffic", parsed.ilTraffic))
    return false;
  optionalSearch(json, "us2", "us2_traffic", parsed.us2, sizeof(parsed.us2), parsed.us2Traffic);
  optionalSearch(json, "il2", "il2_traffic", parsed.il2, sizeof(parsed.il2), parsed.il2Traffic);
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
