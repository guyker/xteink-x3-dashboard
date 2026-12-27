#include <cassert>
#include <cstring>
#include "../src/trends.h"

int main() {
  Trends::Report report = {};
  const char *digest =
      "{\"v\":1,\"generated\":1798400000,\"us\":\"patriots game today\","
      "\"us_traffic\":2000,\"il\":\"בנק ישראל\",\"il_traffic\":2000,"
      "\"topic\":\"Science and technology\",\"description\":\"A useful description.\","
      "\"category\":\"science-tech\"}";
  assert(Trends::parse(digest, report));
  assert(report.available && report.generated == 1798400000);
  assert(!strcmp(report.us, "patriots game today") && report.usTraffic == 2000);
  assert(!strcmp(report.il, "בנק ישראל") && report.ilTraffic == 2000);
  assert(!strcmp(report.topic, "Science and technology"));
  assert(!strcmp(report.description, "A useful description."));
  assert(!strcmp(report.category, "science-tech") && Trends::valid(report));
  // Digests without second searches still parse, leaving them empty.
  assert(!report.us2[0] && !report.il2[0] && !report.us2Traffic && !report.il2Traffic);

  Trends::Report two = {};
  assert(Trends::parse(
      "{\"v\":1,\"generated\":5,\"us\":\"a\",\"us_traffic\":50000,\"us2\":\"b\","
      "\"us2_traffic\":20000,\"il\":\"הפועל\",\"il_traffic\":10000,\"il2\":\"weather\","
      "\"il2_traffic\":5000,\"topic\":\"\",\"description\":\"\",\"category\":\"\"}", two));
  assert(!strcmp(two.us, "a") && !strcmp(two.us2, "b") && two.us2Traffic == 20000);
  assert(!strcmp(two.il2, "weather") && two.il2Traffic == 5000);
  Trends::Report noTraffic = {};
  assert(Trends::parse(
      "{\"v\":1,\"generated\":5,\"us\":\"a\",\"us_traffic\":1,\"us2\":\"b\","
      "\"il\":\"c\",\"il_traffic\":1,\"topic\":\"\",\"description\":\"\",\"category\":\"\"}",
      noTraffic));
  assert(!noTraffic.us2[0]);

  Trends::Report unchanged = report;
  unchanged.fetchedAt = unchanged.generated;
  assert(!Trends::parse("{\"v\":2,\"generated\":1}", report));
  assert(!strcmp(report.topic, "Science and technology"));
  assert(!Trends::parse("{\"v\":1,\"generated\":1}", report));
  assert(Trends::stale(1798400000 + Trends::STALE_AFTER_S + 1, unchanged));
  assert(!Trends::stale(1798400000 + Trends::STALE_AFTER_S - 1, unchanged));

  Trends::Report broken = {};
  memset(broken.us, 'x', sizeof(broken.us));
  assert(!Trends::valid(broken));
  Trends::Report brokenSecond = {};
  memset(brokenSecond.il2, 'x', sizeof(brokenSecond.il2));
  assert(!Trends::valid(brokenSecond));
}
