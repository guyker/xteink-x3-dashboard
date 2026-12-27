#include <cassert>
#include <cstring>
#include "../src/trends.h"

int main() {
  // An older digest (first searches only) still parses; the rest stays empty.
  Trends::Report report = {};
  const char *digest =
      "{\"v\":1,\"generated\":1798400000,\"us\":\"patriots game today\","
      "\"us_traffic\":2000,\"il\":\"בנק ישראל\",\"il_traffic\":2000,"
      "\"topic\":\"Science and technology\",\"description\":\"A useful description.\","
      "\"category\":\"science-tech\"}";
  assert(Trends::parse(digest, report));
  assert(report.available && report.generated == 1798400000);
  assert(!strcmp(report.us.searches[0].title, "patriots game today"));
  assert(report.us.searches[0].traffic == 2000);
  assert(!strcmp(report.il.searches[0].title, "בנק ישראל"));
  assert(!strcmp(report.topic, "Science and technology"));
  assert(!strcmp(report.category, "science-tech") && Trends::valid(report));
  assert(!report.us.searches[1].title[0] && !report.il.searches[2].title[0]);
  assert(report.us.searches[0].kind == Trends::Kind::None && !report.us.searches[0].started);
  assert(!report.us.news[0] && !report.us.source[0]);

  Trends::Report full = {};
  assert(Trends::parse(
      "{\"v\":1,\"generated\":5,\"us\":\"a vs b\",\"us_traffic\":50000,\"us_started\":100,"
      "\"us_kind\":\"sport\",\"us2\":\"b\",\"us2_traffic\":20000,\"us2_kind\":\"screen\","
      "\"us3\":\"c\",\"us3_traffic\":300,\"us3_kind\":\"unknown\","
      "\"us_news\":\"Preview: \\\"A\\\" plays B\",\"us_source\":\"ESPN\","
      "\"il\":\"הפועל\",\"il_traffic\":10000,\"il_kind\":\"weather\",\"il2\":\"רכבת\","
      "\"il2_traffic\":500,\"il2_kind\":\"transit\",\"il_news\":\"כותרת\","
      "\"topic\":\"\",\"description\":\"\",\"category\":\"\"}", full));
  const Trends::Region &us = full.us;
  assert(us.searches[0].started == 100 && us.searches[0].kind == Trends::Kind::Sport);
  assert(!strcmp(us.searches[1].title, "b") && us.searches[1].kind == Trends::Kind::Screen);
  assert(us.searches[2].traffic == 300 && us.searches[2].kind == Trends::Kind::None);
  assert(!strcmp(us.news, "Preview: \"A\" plays B") && !strcmp(us.source, "ESPN"));
  assert(full.il.searches[0].kind == Trends::Kind::Weather);
  assert(full.il.searches[1].kind == Trends::Kind::Transit && !full.il.searches[2].title[0]);
  // A headline without its source is dropped.
  assert(!full.il.news[0]);

  // A later search without traffic is ignored; a missing first search fails.
  Trends::Report partial = {};
  assert(Trends::parse(
      "{\"v\":1,\"generated\":5,\"us\":\"a\",\"us_traffic\":1,\"us2\":\"b\","
      "\"il\":\"c\",\"il_traffic\":1,\"topic\":\"\",\"description\":\"\",\"category\":\"\"}",
      partial));
  assert(!partial.us.searches[1].title[0]);
  assert(!Trends::parse(
      "{\"v\":1,\"generated\":5,\"us\":\"a\",\"us_traffic\":1,"
      "\"topic\":\"\",\"description\":\"\",\"category\":\"\"}", partial));

  Trends::Report unchanged = report;
  unchanged.fetchedAt = unchanged.generated;
  assert(!Trends::parse("{\"v\":2,\"generated\":1}", report));
  assert(!strcmp(report.topic, "Science and technology"));
  assert(!Trends::parse("{\"v\":1,\"generated\":1}", report));
  assert(Trends::stale(1798400000 + Trends::STALE_AFTER_S + 1, unchanged));
  assert(!Trends::stale(1798400000 + Trends::STALE_AFTER_S - 1, unchanged));

  Trends::Report broken = {};
  memset(broken.il.searches[2].title, 'x', sizeof(broken.il.searches[2].title));
  assert(!Trends::valid(broken));
  Trends::Report badKind = {};
  badKind.us.searches[1].kind = static_cast<Trends::Kind>(9);
  assert(!Trends::valid(badKind));
  Trends::Report badNews = {};
  memset(badNews.us.news, 'x', sizeof(badNews.us.news));
  assert(!Trends::valid(badNews));

  // History fields: marks, the shared flag, #1 start time, earlier #1s and tally.
  Trends::Report history = {};
  assert(Trends::parse(
      "{\"v\":1,\"generated\":5,\"us\":\"a\",\"us_traffic\":1,\"us_mark\":\"up\","
      "\"us_both\":1,\"us2\":\"b\",\"us2_traffic\":1,\"us2_mark\":\"new\",\"us3\":\"c\","
      "\"us3_traffic\":1,\"us3_mark\":\"odd\",\"us_top_since\":1798400000,"
      "\"us_earlier\":\"1798390000 weather|1798395000 הפועל תל אביב\",\"us_mix\":\"5,2,1,0\","
      "\"il\":\"d\",\"il_traffic\":1,\"il_both\":2,\"il_mix\":\"1,2\","
      "\"topic\":\"\",\"description\":\"\",\"category\":\"\"}", history));
  const Trends::Region &h = history.us;
  assert(h.searches[0].mark == Trends::Mark::Up && h.searches[0].both == 1);
  assert(h.searches[1].mark == Trends::Mark::New && h.searches[2].mark == Trends::Mark::None);
  assert(h.topSince == 1798400000 && h.mix[0] == 5 && h.mix[1] == 2 && h.mix[3] == 0);
  assert(!history.il.searches[0].both && !history.il.topSince && !history.il.earlier[0]);
  // A malformed tally is ignored as a whole.
  assert(!history.il.mix[0] && !history.il.mix[1]);
  assert(Trends::valid(history));

  Trends::Earlier entries[Trends::EARLIER_MAX];
  assert(Trends::earlierEntries(h.earlier, entries, Trends::EARLIER_MAX) == 2);
  assert(entries[0].at == 1798390000 && !strcmp(entries[0].title, "weather"));
  assert(!strcmp(entries[1].title, "הפועל תל אביב"));
  assert(Trends::earlierEntries("12 a|bad|13 b", entries, Trends::EARLIER_MAX) == 1);
  assert(Trends::earlierEntries("", entries, Trends::EARLIER_MAX) == 0);
  // An over-long Hebrew title is cut at a character boundary, not mid-letter.
  assert(Trends::earlierEntries("1 אאאאאאאאאאאאאאאאאאאא", entries, 1) == 1);
  assert(strlen(entries[0].title) == 30);
  Trends::Report badMark = {};
  badMark.il.searches[0].mark = static_cast<Trends::Mark>(7);
  assert(!Trends::valid(badMark));
}