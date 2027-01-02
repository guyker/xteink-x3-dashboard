#include <cassert>
#include <iostream>
#include <iterator>
#include <string>
#include "../src/wsl.h"

int main(int argc, char **) {
  Wsl::Report report = {};
  if (argc > 1) {
    const std::string json{std::istreambuf_iterator<char>(std::cin), {}};
    assert(Wsl::parse(json.c_str(), report) && Wsl::valid(report));
    return 0;
  }
  const std::string calendar = R"({"v":1,"generated":1798819200,"year":2027,"count":2,)"
      R"("s1":"Bells Beach","s1p":"Australia","s1d":20902,"s1e":20912,)"
      R"("s1a":1805893200,"s1b":1806847200,)"
      R"("s2":"Margaret River","s2p":"Australia","s2d":20917,"s2e":20927,)"
      R"("s2a":1807200000,"s2b":1808150400})";
  assert(Wsl::parse(calendar.c_str(), report));
  assert(report.count == 2 && !report.counted && !report.finalePoints);
  assert(report.breakType(0) == Wsl::BreakType::Unknown);
  const auto first = report.stops[0], last = report.stops[1];
  assert(Wsl::position(report, 0).phase == Wsl::Phase::Unknown);
  assert(first.openOffset == 660 && first.closeOffset == 600);
  assert(Wsl::position(report, first.opens() - 1).phase == Wsl::Phase::Upcoming);
  assert(Wsl::position(report, first.opens()).phase == Wsl::Phase::Open);
  assert(Wsl::position(report, first.closes() - 1).phase == Wsl::Phase::Open);
  assert(Wsl::position(report, first.closes()).index == 1);
  assert(Wsl::position(report, last.closes()).phase == Wsl::Phase::Ended);
  assert(Wsl::windowDay(first, first.opens()) == 0);  // Older feed, DST boundary unknown.
  assert(Wsl::windowDay(last, last.opens() + 86400) == 2);

  const auto updated = calendar.substr(0, calendar.size() - 1) + R"(,"s1t":20913,"s1k":2,"s2k":1})";
  assert(Wsl::parse(updated.c_str(), report));
  assert(report.breakType(0) == Wsl::BreakType::Point);
  assert(report.breakType(1) == Wsl::BreakType::Reef);
  assert(!Wsl::parse((calendar.substr(0, calendar.size() - 1) + R"(,"s2k":5})").c_str(), report));
  const auto bells = report.stops[0];
  assert(Wsl::windowDays(bells) == 11);
  assert(Wsl::windowDay(bells, bells.opens() + 3 * 86400 - 1) == 3);
  assert(Wsl::windowDay(bells, bells.opens() + 3 * 86400) == 4);
  // Clocks fall back on Apr 4, which remains day 11 for a full 25 hours.
  assert(Wsl::windowDay(bells, bells.closes() - 3601) == 11);
  assert(Wsl::windowDay(bells, bells.closes() - 1) == 11);
  assert(Wsl::windowDay(bells, bells.closes()) == 0);
  auto midWindowChange = bells;
  midWindowChange.offsetChangeDay = bells.firstDay + 5;
  const int64_t newMidnight = midWindowChange.offsetChangeDay * 86400LL - 600 * 60;
  assert(Wsl::windowDay(midWindowChange, newMidnight - 1) == 5);
  assert(Wsl::windowDay(midWindowChange, newMidnight) == 6);
  const auto invalidChange = calendar.substr(0, calendar.size() - 1) + R"(,"s1t":20902})";
  assert(!Wsl::parse(invalidChange.c_str(), report));

  assert(!report.guideStop && !report.guidePlace[0] && !report.alertExpires);
  const auto guided = calendar.substr(0, calendar.size() - 1) +
      R"(,"g":2,"gw":"Left and right reef","gn":"Powerful peak.","countries":1,)"
      R"("ax":1806000000,"at":"Dates changed","al":"Window moved."})";
  assert(Wsl::parse(guided.c_str(), report));
  assert(report.guideStop == 2 && !strcmp(report.guidePlace, "Australia"));
  assert(!strcmp(report.guideWave, "Left and right reef") && report.countries == 1);
  assert(report.alertActive(0) && report.alertActive(1805999999) && !report.alertActive(1806000000));
  for (const char *extra : {R"(,"g":3})", R"(,"ax":1806000000,"at":"Dates"})",
                            R"(,"gw":"Reef"})", R"(,"countries":3})"})
    assert(!Wsl::parse((calendar.substr(0, calendar.size() - 1) + extra).c_str(), report));
  Wsl::Report guide = report;
  assert(Wsl::valid(guide));
  guide.guidePlace[0] = '\0';
  assert(!Wsl::valid(guide));
  guide = report;
  guide.alertText[0] = '\0';
  assert(!Wsl::valid(guide));
  guide = report;
  memset(guide.guideNote, 'X', Wsl::NOTE);
  assert(!Wsl::valid(guide));
  assert(Wsl::parse(updated.c_str(), report));
  assert(Wsl::daysUntil(report.stops[1], report.stops[0].closes()) == 5);
  assert(Wsl::daysUntil(report.stops[1], report.stops[1].opens() - 1) == 1);
  assert(Wsl::daysUntil(report.stops[1], report.stops[1].opens()) == 0);

  for (const auto &bad : {std::string(R"({"v":2,"generated":1,"year":2027,"count":1})"),
                         std::string(R"({"v":1,"generated":1,"year":2027,"count":1})"),
                         std::string(R"({"v":1,"generated":1.25,)") + calendar.substr(calendar.find("\"year\""))}) {
    assert(!Wsl::parse(bad.c_str(), report));
    assert(report.count == 2);
  }
  std::string oversized = calendar;
  oversized.replace(oversized.find("Bells Beach"), strlen("Bells Beach"), 20, 'X');
  assert(!Wsl::parse(oversized.c_str(), report));
  assert(!Wsl::parse((calendar.substr(0, calendar.size() - 1) + ",").c_str(), report));

  Wsl::Snapshot snapshot = {};
  RetainedValue::save(snapshot, report);
  Wsl::Report restored = {};
  assert(RetainedValue::restore(snapshot, restored) && Wsl::valid(restored));
  assert(restored.breakType(1) == Wsl::BreakType::Reef);
  restored.breakTypes[0] = 0xf0;
  assert(!Wsl::valid(restored));
  restored = report;
  memset(restored.stops[1].name, 'X', Wsl::NAME);
  assert(!Wsl::valid(restored));
  restored = report;
  restored.stops[0].closeOffset = 900;
  assert(!Wsl::valid(restored));
}
