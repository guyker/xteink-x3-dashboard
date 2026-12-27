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
}
