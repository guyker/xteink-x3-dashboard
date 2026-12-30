// Markets brief digest (tools/markets_digest.py): an edition, AI or template
// text, and five number tiles with sparklines. Parsed with Sport's key scanner
// and kept across deep sleep in its own RTC snapshot.
#pragma once
#include "retained_value.h"
#include "sport.h"

namespace Markets {
// Buffer sizes; the digest's byte limits are these minus one.
constexpr size_t TONE = 12, WHEN = 16, HEAD = 64, BULLET = 96;
constexpr size_t LABEL = 10, VALUE = 12, NOTE = 20;
constexpr size_t BULLETS = 4, TILES = 5, SPARK = 8;
constexpr uint8_t SPARK_MAX = 99;

enum class Edition : uint8_t { Morning, Afternoon, Evening, WeekAhead };
// Same order as CATEGORIES in tools/markets_digest.py; append only.
enum class Category : uint8_t {
  None, Rates, Shekel, Energy, Metals, Fed, Boi, Next, Crypto, Economy, Risk, Fx
};

struct Bullet {
  char text[BULLET] = {};
  Category category = Category::None;
};

struct Tile {
  char label[LABEL] = {};
  char value[VALUE] = {};
  char note[NOTE] = {};
  uint8_t spark[SPARK] = {};  // 0 (lowest) to SPARK_MAX (highest).
  uint8_t points = 0;
  uint8_t old = 0;
  uint8_t ai = 0;  // Picked by Copilot rather than fixed in the config.
};

struct Report {
  int64_t generated = 0, fetchedAt = 0;
  char tone[TONE] = {};
  char when[WHEN] = {};  // When this brief was written, e.g. "Wed 07:52".
  char next[WHEN] = {};  // The next brief, e.g. "16:52" or "Sun 07:52".
  char head[HEAD] = {};
  Bullet bullets[BULLETS];
  Tile tiles[TILES];
  Edition edition = Edition::Morning;
  uint8_t ai = 0, available = 0;
};
using Snapshot = RetainedValue::Snapshot<Report>;
static_assert(sizeof(Snapshot) <= 1200, "Markets RTC snapshot exceeds its budget");

template <size_t N>
inline bool printable(const char (&text)[N]) {
  if (!Sport::terminated(text)) return false;
  for (const char *at = text; *at; ++at)
    if (static_cast<uint8_t>(*at) < 32 || static_cast<uint8_t>(*at) >= 127) return false;
  return true;
}

// Also runs on restored RTC bytes, so nothing is assumed.
inline bool valid(const Report &report) {
  if (report.available > 1 || report.ai > 1 || report.edition > Edition::WeekAhead) return false;
  if (report.available && (report.generated <= 0 || !report.head[0])) return false;
  if (!printable(report.tone) || !printable(report.when) || !printable(report.next) ||
      !printable(report.head))
    return false;
  for (const auto &bullet : report.bullets)
    if (!printable(bullet.text) || bullet.category > Category::Fx) return false;
  for (const auto &tile : report.tiles) {
    if (!printable(tile.label) || !printable(tile.value) || !printable(tile.note) ||
        tile.points > SPARK || tile.points == 1 || tile.old > 1 || tile.ai > 1)
      return false;
    for (uint8_t i = 0; i < tile.points; i++)
      if (tile.spark[i] > SPARK_MAX) return false;
  }
  return true;
}

inline bool ranged(const char *json, const char *key, int64_t low, int64_t high,
                   int64_t &value) {
  return Sport::intValue(json, key, value) && value >= low && value <= high;
}

// Two decimal digits per point, e.g. "0042..99"; empty for no sparkline.
inline bool sparkline(const char *text, Tile &tile) {
  const size_t length = strlen(text);
  if (length % 2 || length > 2 * SPARK || length == 2) return false;
  for (size_t i = 0; i < length; i += 2) {
    if (text[i] < '0' || text[i] > '9' || text[i + 1] < '0' || text[i + 1] > '9') return false;
    tile.spark[i / 2] = static_cast<uint8_t>((text[i] - '0') * 10 + text[i + 1] - '0');
  }
  tile.points = static_cast<uint8_t>(length / 2);
  return true;
}

// Missing optional keys leave their fields empty, so older digests still parse.
inline bool parse(const char *json, Report &report) {
  Report parsed = {};
  int64_t version, value;
  if (!Sport::intValue(json, "v", version) || version != 1 ||
      !Sport::intValue(json, "generated", parsed.generated) ||
      !Sport::stringValue(json, "head", parsed.head, sizeof(parsed.head)))
    return false;
  if (Sport::findValue(json, "edition")) {
    if (!ranged(json, "edition", 0, static_cast<int64_t>(Edition::WeekAhead), value)) return false;
    parsed.edition = static_cast<Edition>(value);
  }
  if (Sport::findValue(json, "ai")) {
    if (!ranged(json, "ai", 0, 1, value)) return false;
    parsed.ai = static_cast<uint8_t>(value);
  }
  const struct { const char *key; char *out; size_t size; } texts[] = {
      {"tone", parsed.tone, sizeof(parsed.tone)},
      {"when", parsed.when, sizeof(parsed.when)},
      {"next", parsed.next, sizeof(parsed.next)}};
  for (const auto &text : texts)
    if (Sport::findValue(json, text.key) && !Sport::stringValue(json, text.key, text.out, text.size))
      return false;
  char key[16];
  for (size_t i = 0; i < BULLETS; i++) {
    auto &bullet = parsed.bullets[i];
    snprintf(key, sizeof(key), "b%u", static_cast<unsigned>(i));
    if (!Sport::findValue(json, key)) continue;
    if (!Sport::stringValue(json, key, bullet.text, sizeof(bullet.text))) return false;
    snprintf(key, sizeof(key), "b%u_cat", static_cast<unsigned>(i));
    if (Sport::findValue(json, key)) {
      if (!ranged(json, key, 0, static_cast<int64_t>(Category::Fx), value)) return false;
      bullet.category = static_cast<Category>(value);
    }
  }
  for (size_t i = 0; i < TILES; i++) {
    auto &tile = parsed.tiles[i];
    snprintf(key, sizeof(key), "t%u_label", static_cast<unsigned>(i));
    if (!Sport::findValue(json, key)) continue;
    char spark[2 * SPARK + 2] = {};
    if (!Sport::stringValue(json, key, tile.label, sizeof(tile.label))) return false;
    snprintf(key, sizeof(key), "t%u_val", static_cast<unsigned>(i));
    if (!Sport::stringValue(json, key, tile.value, sizeof(tile.value))) return false;
    snprintf(key, sizeof(key), "t%u_note", static_cast<unsigned>(i));
    if (Sport::findValue(json, key) && !Sport::stringValue(json, key, tile.note, sizeof(tile.note)))
      return false;
    snprintf(key, sizeof(key), "t%u_old", static_cast<unsigned>(i));
    if (Sport::findValue(json, key)) {
      if (!ranged(json, key, 0, 1, value)) return false;
      tile.old = static_cast<uint8_t>(value);
    }
    snprintf(key, sizeof(key), "t%u_ai", static_cast<unsigned>(i));
    if (Sport::findValue(json, key)) {
      if (!ranged(json, key, 0, 1, value)) return false;
      tile.ai = static_cast<uint8_t>(value);
    }
    snprintf(key, sizeof(key), "t%u_spark", static_cast<unsigned>(i));
    if (Sport::findValue(json, key) &&
        (!Sport::stringValue(json, key, spark, sizeof(spark)) || !sparkline(spark, tile)))
      return false;
  }
  parsed.available = 1;
  if (!valid(parsed)) return false;
  report = parsed;
  return true;
}
}  // namespace Markets
