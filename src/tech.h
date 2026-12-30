// Tech & AI brief digest (tools/tech_digest.py): a lead story, two more
// stories (any topic) and a takeaway, written by Copilot from news
// headlines (or the headlines as published, AUTO). Parsed with Sport's key
// scanner and kept across deep sleep in its own RTC snapshot.
#pragma once
#include "markets.h"
#include "retained_value.h"
#include "sport.h"

namespace Tech {
// Buffer sizes; the digest's byte limits are these minus one.
constexpr size_t WHEN = 16, LEAD_TITLE = 72, LEAD_TEXT = 128, TITLE = 32, TEXT = 72, TAKE = 72;
constexpr size_t COVER = 16;        // Coverage pill, e.g. "6 reports", "HN 1315 pts".
constexpr size_t MOOD_HISTORY = 8;  // Up to seven moods ("1".."5"), oldest first.
constexpr size_t STORIES = 2;  // Besides the lead.
constexpr uint8_t MOOD_MAX = 5;  // 1 COLD .. 5 HOT; 0 none.
constexpr uint8_t RUN_MAX = 10;  // Story run: 0 none, 1 NEW, n DAY n-1 (DAY 1: seen earlier today).
constexpr size_t EVENT = 12;     // Countdown name, e.g. "CES".
constexpr uint8_t EVENT_DAYS_MAX = 99;
constexpr size_t WEEK_ROWS = 5, WEEK_TITLE = 56, WEEK_DAY = 8;  // Week in review.

// Same order as ICONS, SIGNALS and LENSES in tools/tech_digest.py; append only.
enum class Icon : uint8_t { None, Ai, Chip, Cloud, Code, Deal, Security, Power, Policy, Israel, World };
enum class Signal : uint8_t { None, Up, Down, Flat, Alert };
// Whom a story matters to, drawn as a black tab: </>, a rising chart, a globe.
enum class Lens : uint8_t { None, Dev, Money, World };

struct Story {
  char title[TITLE] = {};  // Empty in AUTO briefs: the text is a headline.
  char text[TEXT] = {};
  Icon icon = Icon::None;
  Signal signal = Signal::None;
  Lens lens = Lens::None;
  uint8_t run = 0, watch = 0;  // watch: a headline names something on the watch list.
  char cover[COVER] = {};
  uint32_t published = 0;  // The newest headline's time (Unix seconds), 0 unknown.
};

// One row of the week in review: a lead story, its brief ("Mon AM") and mood.
struct WeekRow {
  char title[WEEK_TITLE] = {};
  char day[WEEK_DAY] = {};
  uint8_t mood = 0;
};

struct Report {
  int64_t generated = 0, fetchedAt = 0;
  char edition[WHEN] = {};  // "Morning", "Evening".
  char when[WHEN] = {};     // When this brief was written, e.g. "Wed 07:52".
  char next[WHEN] = {};     // The next brief, e.g. "19:52" or "Sun 07:52".
  char leadTitle[LEAD_TITLE] = {};
  char lead[LEAD_TEXT] = {};
  Icon leadIcon = Icon::None;
  Lens leadLens = Lens::None;
  char leadCover[COVER] = {};
  uint8_t leadRun = 0, leadWatch = 0;
  uint32_t leadPublished = 0;
  Story story[STORIES];
  char take[TAKE] = {};
  char moods[MOOD_HISTORY] = {};  // The last briefs' moods, the current one last.
  uint8_t mood = 0, ai = 0, available = 0;
  char event[EVENT] = {};  // The nearest event, empty for none.
  uint8_t eventDays = 0;   // Days until it starts; 0 while it runs.
  uint8_t weekly = 0;      // 1: show the week in review instead of the brief.
  WeekRow week[WEEK_ROWS];
};
using Snapshot = RetainedValue::Snapshot<Report>;
static_assert(sizeof(Snapshot) <= 1024, "Tech RTC snapshot exceeds its budget");

inline bool valid(const Story &story) {
  return Markets::printable(story.title) && Markets::printable(story.text) &&
         Markets::printable(story.cover) && story.run <= RUN_MAX && story.watch <= 1 &&
         story.icon <= Icon::World && story.signal <= Signal::Alert && story.lens <= Lens::World;
}

// Also runs on restored RTC bytes, so nothing is assumed.
inline bool valid(const Report &report) {
  if (report.available > 1 || report.ai > 1 || report.mood > MOOD_MAX ||
      report.leadIcon > Icon::World || report.leadLens > Lens::World ||
      report.leadRun > RUN_MAX || report.leadWatch > 1 || report.weekly > 1 ||
      report.eventDays > EVENT_DAYS_MAX || !Markets::printable(report.event))
    return false;
  for (const WeekRow &row : report.week)
    if (!Markets::printable(row.title) || !Markets::printable(row.day) || row.mood > MOOD_MAX)
      return false;
  if (report.available && (report.generated <= 0 || !report.lead[0])) return false;
  if (!Markets::printable(report.edition) || !Markets::printable(report.when) ||
      !Markets::printable(report.next) || !Markets::printable(report.leadTitle) ||
      !Markets::printable(report.lead) || !Markets::printable(report.take) ||
      !Markets::printable(report.leadCover) || !Markets::printable(report.moods))
    return false;
  for (const char *c = report.moods; *c; c++)
    if (*c < '1' || *c > '0' + MOOD_MAX) return false;
  for (size_t i = 0; i < STORIES; i++)
    if (!valid(report.story[i])) return false;
  return true;
}

inline bool optionalText(const char *json, const char *key, char *out, size_t size) {
  return !Sport::findValue(json, key) || Sport::stringValue(json, key, out, size);
}

template <typename T>
inline bool optionalId(const char *json, const char *key, T high, T &out) {
  if (!Sport::findValue(json, key)) return true;
  int64_t value;
  if (!Markets::ranged(json, key, 0, static_cast<int64_t>(high), value)) return false;
  out = static_cast<T>(value);
  return true;
}

inline bool optionalTime(const char *json, const char *key, uint32_t &out) {
  if (!Sport::findValue(json, key)) return true;
  int64_t value;
  if (!Markets::ranged(json, key, 0, INT64_C(0xFFFFFFFF), value)) return false;
  out = static_cast<uint32_t>(value);
  return true;
}

// The run, publication time and watch-list mark of an item ("lead", "s0").
inline bool parseMarks(const char *json, const char *key, uint8_t &run, uint32_t &published,
                       uint8_t &watch) {
  char field[12];
  snprintf(field, sizeof(field), "%s_n", key);
  if (!optionalId(json, field, RUN_MAX, run)) return false;
  snprintf(field, sizeof(field), "%s_p", key);
  if (!optionalTime(json, field, published)) return false;
  snprintf(field, sizeof(field), "%s_w", key);
  return optionalId(json, field, uint8_t{1}, watch);
}

inline bool parseWeek(const char *json, Report &report) {
  if (!optionalId(json, "wk", uint8_t{1}, report.weekly)) return false;
  for (size_t i = 0; i < WEEK_ROWS; i++) {
    WeekRow &row = report.week[i];
    char key[8], field[12];
    snprintf(key, sizeof(key), "w%u", static_cast<unsigned>(i));
    if (!optionalText(json, key, row.title, sizeof(row.title))) return false;
    snprintf(field, sizeof(field), "%s_d", key);
    if (!optionalText(json, field, row.day, sizeof(row.day))) return false;
    snprintf(field, sizeof(field), "%s_m", key);
    if (!optionalId(json, field, MOOD_MAX, row.mood)) return false;
  }
  return true;
}

inline bool parseStory(const char *json, size_t index, Story &story) {
  char key[8];
  snprintf(key, sizeof(key), "s%u", static_cast<unsigned>(index));
  if (!Sport::findValue(json, key)) return true;
  if (!Sport::stringValue(json, key, story.text, sizeof(story.text))) return false;
  char field[12];
  snprintf(field, sizeof(field), "%s_t", key);
  if (!optionalText(json, field, story.title, sizeof(story.title))) return false;
  snprintf(field, sizeof(field), "%s_i", key);
  if (!optionalId(json, field, Icon::World, story.icon)) return false;
  snprintf(field, sizeof(field), "%s_s", key);
  if (!optionalId(json, field, Signal::Alert, story.signal)) return false;
  snprintf(field, sizeof(field), "%s_c", key);
  if (!optionalText(json, field, story.cover, sizeof(story.cover))) return false;
  snprintf(field, sizeof(field), "%s_l", key);
  if (!optionalId(json, field, Lens::World, story.lens)) return false;
  return parseMarks(json, key, story.run, story.published, story.watch);
}

// Missing optional keys leave their fields empty, so older digests still parse.
inline bool parse(const char *json, Report &report) {
  Report parsed = {};
  int64_t version;
  if (!Sport::intValue(json, "v", version) || version != 1 ||
      !Sport::intValue(json, "generated", parsed.generated) ||
      !Sport::stringValue(json, "lead", parsed.lead, sizeof(parsed.lead)))
    return false;
  if (!optionalId(json, "ai", uint8_t{1}, parsed.ai) ||
      !optionalId(json, "mood", MOOD_MAX, parsed.mood) ||
      !optionalId(json, "lead_i", Icon::World, parsed.leadIcon) ||
      !optionalId(json, "lead_l", Lens::World, parsed.leadLens) ||
      !optionalText(json, "ed", parsed.edition, sizeof(parsed.edition)) ||
      !optionalText(json, "when", parsed.when, sizeof(parsed.when)) ||
      !optionalText(json, "next", parsed.next, sizeof(parsed.next)) ||
      !optionalText(json, "lead_t", parsed.leadTitle, sizeof(parsed.leadTitle)) ||
      !optionalText(json, "take", parsed.take, sizeof(parsed.take)) ||
      !optionalText(json, "lead_c", parsed.leadCover, sizeof(parsed.leadCover)) ||
      !optionalText(json, "mh", parsed.moods, sizeof(parsed.moods)) ||
      !parseMarks(json, "lead", parsed.leadRun, parsed.leadPublished, parsed.leadWatch) ||
      !optionalText(json, "ev", parsed.event, sizeof(parsed.event)) ||
      !optionalId(json, "ev_d", EVENT_DAYS_MAX, parsed.eventDays) || !parseWeek(json, parsed))
    return false;
  for (size_t i = 0; i < STORIES; i++)
    if (!parseStory(json, i, parsed.story[i])) return false;
  parsed.available = 1;
  if (!valid(parsed)) return false;
  report = parsed;
  return true;
}
}  // namespace Tech
