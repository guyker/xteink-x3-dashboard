#include <cassert>
#include <cstring>
#include "../src/sport.h"

using namespace Sport;

static const char *DIGEST =
    "{\"v\":1,\"generated\":1798279200,\"year\":2026,"
    "\"story\":\"Peers to \\\"retire\\\" after Aussie Open\","
    "\"e_title\":\"NEXT\",\"e_name\":\"Brisbane\",\"e_sub\":\"ATP 250\","
    "\"e_start\":\"2027-01-04\",\"e_surface\":\"hard\",\"e_round\":\"\","
    "\"e_match\":\"\",\"e_match_utc\":0,\"e_more\":\"+ Hong Kong, Auckland\","
    "\"p_title\":\"AO PICK\",\"p_big\":\"31%\",\"p_line\":\"A. Zverev\","
    "\"p_detail\":\"Sinner 24% - Alcaraz 12%\","
    "\"x_title\":\"UPSET\",\"x_big\":\"#87\",\"x_line\":\"beat #4\",\"x_detail\":\"Paris R2\","
    "\"segments\":\"hard:1-90,clay:91-160,grass:161-195,hard:196-280,indoor:281-327\","
    "\"markers\":\"AO:20,RG:150,WIM:186,USO:245,FINALS:318\","
    "\"e_score\":\"6-4 3-2\",\"e_champ\":\"Lehecka\",\"e_left\":19,\"e_total\":127,"
    "\"p_bars\":\"Zverev:31,de Minaur:24,Alcaraz:12\",\"p_trend\":\"+6\","
    "\"p_path\":\"Next: QF v Fils\",\"x_score\":\"6-4 7-6(5)\","
    "\"x_ladder\":\"Zverev:10350,Sinner:7950\",\"winners\":\"AO:SIN,RG:ALC,XX:ZZZ\","
    "\"note\":\"Australian Open starts in 22 days\"}";

int main() {
  Report r;
  assert(parse(DIGEST, r) && r.available);
  assert(r.generated == 1798279200 && r.year == 2026);
  assert(!strcmp(r.story, "Peers to \"retire\" after Aussie Open"));
  assert(!strcmp(r.event.name, "Brisbane") && !strcmp(r.event.sub, "ATP 250"));
  assert(r.event.surface == Surface::Hard && r.event.matchUtc == 0 && !r.event.match[0]);
  assert(r.event.startDay == daysFromCivil(2027, 1, 4));
  assert(!strcmp(r.pick.big, "31%") && !strcmp(r.extra.title, "UPSET"));
  assert(r.segmentCount == 5 && r.segments[1].surface == Surface::Clay &&
         r.segments[1].from == 91 && r.segments[4].to == 327);
  assert(r.markerCount == 5 && !strcmp(r.markers[4].label, "FINALS") && r.markers[0].day == 20);
  // Additions: live score, champion, Grand Slam progress, bars, trend, path,
  // score, ladder, winners on their markers and the note.
  assert(!strcmp(r.event.score, "6-4 3-2") && !strcmp(r.event.champion, "Lehecka"));
  assert(r.event.left == 19 && r.event.total == 127);
  assert(r.barCount == 3 && !strcmp(r.bars[1].name, "de Minaur") && r.bars[1].percent == 24);
  assert(r.trend == 6 && !strcmp(r.pick.foot, "Next: QF v Fils"));
  assert(!strcmp(r.extra.foot, "6-4 7-6(5)"));
  assert(r.rungCount == 2 && r.rungs[0].points == 10350 && !strcmp(r.rungs[1].name, "Sinner"));
  assert(!strcmp(r.markers[0].winner, "SIN") && !strcmp(r.markers[1].winner, "ALC") &&
         !r.markers[2].winner[0]);
  assert(!strcmp(r.note, "Australian Open starts in 22 days"));
  // Bad lists stop at the bad entry; bad progress and trends are ignored or capped.
  Bar bars[MAX_BARS];
  assert(parsePairs("A:10,B:101,C:5", bars, MAX_BARS, &Bar::percent, 100) == 1);
  assert(parsePairs("A:10,:5", bars, MAX_BARS, &Bar::percent, 100) == 1);
  assert(parsePairs("A:x", bars, MAX_BARS, &Bar::percent, 100) == 0);
  assert(parsePairs("Averyveryverylongname:9", bars, MAX_BARS, &Bar::percent, 100) == 1 &&
         strlen(bars[0].name) == LABEL - 1);
  Report odd;
  assert(parse("{\"v\":1,\"story\":\"s\",\"e_name\":\"n\",\"e_left\":9,\"e_total\":5,"
               "\"p_trend\":\"-300\"}", odd));
  assert(odd.event.total == 0 && odd.event.left == 0 && odd.trend == -99 && !odd.barCount);

  // Venue weather, head-to-head, model verdict, bracket and Race.
  Report more;
  assert(parse("{\"v\":1,\"story\":\"s\",\"e_name\":\"n\",\"e_temp\":-3,\"e_rain\":40,"
               "\"e_h2h\":\"3-1\",\"p_model\":\"Model's pick, 31%\","
               "\"p_draw\":\"A:60,B:40,C:0,D:100\",\"p_race\":\"E:4000,F:3900\","
               "\"p_race_from\":7}", more));
  assert(more.event.hasTemperature && more.event.temperature == -3 && more.event.rain == 40);
  assert(!strcmp(more.event.h2h, "3-1") && !strcmp(more.pick.tail, "Model's pick, 31%"));
  assert(more.drawCount == 4 && more.draw[3].percent == 100 && !strcmp(more.draw[2].name, "C"));
  assert(more.raceCount == 2 && more.raceFrom == 7 && more.race[1].points == 3900);
  Snapshot kept;
  save(kept, more);
  Report back = {};
  assert(restore(kept, back) && back.drawCount == 4 && back.raceFrom == 7 &&
         back.event.temperature == -3 && !strcmp(back.event.h2h, "3-1"));
  // Rain needs a temperature; odd draws and a Race without its first place are dropped.
  assert(parse("{\"v\":1,\"story\":\"s\",\"e_name\":\"n\",\"e_temp\":61,\"e_rain\":40,"
               "\"p_draw\":\"A:60,B:40,C:0\",\"p_race\":\"E:4000\"}", more));
  assert(!more.event.hasTemperature && more.event.rain == NO_RAIN);
  assert(!more.drawCount && !more.raceCount);
  assert(parse("{\"v\":1,\"story\":\"s\",\"e_name\":\"n\",\"e_temp\":20,\"e_rain\":101,"
               "\"p_race\":\"E:4000\",\"p_race_from\":0}", more));
  assert(more.event.hasTemperature && more.event.rain == NO_RAIN && !more.raceCount);

  // Rejected: wrong version, no story; long text is cut, not overflowed.
  Report bad = r;
  assert(!parse("{\"v\":2,\"story\":\"x\",\"e_name\":\"y\"}", bad));
  assert(!parse("{\"v\":1,\"e_name\":\"y\"}", bad) && bad.available);
  char small[6];
  assert(stringValue("{\"k\":\"abcdefghij\"}", "k", small, sizeof(small)) &&
         !strcmp(small, "abcde"));
  assert(!stringValue("{\"k\":\"open", "k", small, sizeof(small)));
  assert(stringValue("{\"k\":\"caf\\u00e9\"}", "k", small, sizeof(small)) &&
         !strcmp(small, "caf?"));

  // Dates, clock and countdown at UTC+2.
  char text[40];
  dateLabel(r.event.startDay, text, sizeof(text));
  assert(!strcmp(text, "Jan 4"));
  const int64_t now = 1798279200;  // 2026-12-26 10:00 UTC, 12:00 local.
  countdown(r.event, now, 120, text, sizeof(text));
  assert(!strcmp(text, "in 9 days - Hard"));
  EventTile e = r.event;
  e.startDay = localDay(now, 120) + 1;
  countdown(e, now, 120, text, sizeof(text));
  assert(!strcmp(text, "Tomorrow - Hard"));
  e.startDay -= 2;
  e.surface = Surface::Unknown;
  countdown(e, now, 120, text, sizeof(text));
  assert(!strcmp(text, "Started"));
  clockLabel(now + 3 * 3600 + 30 * 60, 120, text, sizeof(text));
  assert(!strcmp(text, "15:30"));
  localTimestamp(now, 120, text, sizeof(text));
  assert(!strcmp(text, "2026-12-26T12:00"));
  localTimestamp(daysFromCivil(2026, 12, 26) * 86400LL + 22 * 3600, 120, text, sizeof(text));
  assert(!strcmp(text, "2026-12-27T00:00"));
  digestClockLabel(now, 120, text, sizeof(text));
  assert(!strcmp(text, "12:00"));
  digestClockLabel(0, 120, text, sizeof(text));
  assert(!strcmp(text, "--:--"));
  assert(localDay(daysFromCivil(2026, 12, 26) * 86400LL + 22 * 3600, 120) ==
         daysFromCivil(2026, 12, 27));
  int year = 0;
  assert(dayOfYear(daysFromCivil(2026, 12, 26), year) == 360 && year == 2026);
  assert(dayNumber("2027-13-01") == -1 && dayNumber("bad") == -1);
  assert(dayNumber("2026-02-31") == -1 && dayNumber("2026-02-29") == -1);
  assert(dayNumber("2028-02-29") == daysFromCivil(2028, 2, 29));

  // A key's text inside another value does not match the key.
  char value[8];
  assert(stringValue("{\"story\":\"\\\"k\\\":\\\"no\\\"\",\"k\":\"yes\"}", "k", value,
                     sizeof(value)) && !strcmp(value, "yes"));
  int64_t number = 0;
  assert(intValue("{\"s\":\"\\\"n\\\":5\",\"n\":7}", "n", number) && number == 7);
  assert(!intValue("{\"s\":\"\\\"n\\\":5\"}", "n", number));

  // The strip stays inside a 365-day season.
  Report season;
  assert(parse("{\"v\":1,\"year\":2027,\"story\":\"s\",\"e_name\":\"n\","
               "\"segments\":\"hard:1-90,indoor:281-366,clay:366-366\","
               "\"markers\":\"AO:20,X:366\"}", season));
  assert(season.segmentCount == 2 && season.segments[1].to == 365);
  assert(season.markerCount == 1 && season.markers[0].day == 20);
  assert(parse("{\"v\":1,\"year\":2028,\"story\":\"s\",\"e_name\":\"n\","
               "\"segments\":\"indoor:281-366\"}", season) &&
         season.segments[0].to == 366);

  // The fetch closest to an hour after the last one, at any wake interval.
  assert(due(now, 0, 900));
  assert(!due(now + 2700, now, 900) && due(now + 3600, now, 900));
  assert(!due(now + 2400, now, 1200) && due(now + 3600, now, 1200));
  assert(!due(now + 1800, now, 1800) && due(now + 3600, now, 1800));
  assert(due(now + 7200, now, 7200));             // Slower than hourly: every wake.
  assert(due(now + 3590, now, 900));              // Waking slightly early.
  assert(due(now - 10, now, 900));                // Clock went back.
  assert(!stale(now + 3 * 3600, now, 0) && stale(now + 3 * 3600 + 1, now, 0) && stale(now, 0, 0));
  // A digest kept unchanged at its source ages from its own time, not the fetch.
  assert(stale(now + 600, now, now - 3 * 3600) && !stale(now + 600, now, now - 600));
  assert(dataTime(now, now - 600) == now - 600 && dataTime(now, now + 60) == now);

  // Retained copy: a corrupted byte or a missing terminator is rejected.
  Snapshot snapshot;
  save(snapshot, r);
  Report restored = {};
  assert(restore(snapshot, restored) && !strcmp(restored.event.name, "Brisbane"));
  assert(restored.barCount == 3 && restored.trend == 6 && !strcmp(restored.markers[1].winner, "ALC"));
  snapshot.report.story[0] ^= 1;
  assert(!restore(snapshot, restored));
  save(snapshot, r);
  memset(snapshot.report.pick.line, 'x', sizeof(snapshot.report.pick.line));
  snapshot.checksum = checksum(snapshot.report);
  assert(!restore(snapshot, restored));

  // The empty view names why the digest is missing.
  assert(problemFor(false, -1, false) == Problem::NoNetwork);
  assert(problemFor(true, 404, false) == Problem::NotFound);
  assert(problemFor(true, 503, false) == Problem::Unavailable);
  assert(problemFor(true, -1, false) == Problem::Unavailable);
  assert(problemFor(true, 200, false) == Problem::BadData);
  assert(problemFor(true, 200, true) == Problem::None);
  const char *headline, *hint;
  problemText(Problem::NotFound, headline, hint);
  assert(strstr(headline, "404") && strstr(hint, "GitHub Pages"));
  problemText(Problem::NotTried, headline, hint);
  assert(strstr(headline, "not loaded yet"));
  return 0;
}
