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
  const auto first = report.stops[0], last = report.stops[1];
  assert(Wsl::position(report, 0).phase == Wsl::Phase::Unknown);
  assert(first.openOffset == 660 && first.closeOffset == 600);
  assert(Wsl::position(report, first.opens() - 1).phase == Wsl::Phase::Upcoming);
  assert(Wsl::position(report, first.opens()).phase == Wsl::Phase::Open);
  assert(Wsl::position(report, first.closes() - 1).phase == Wsl::Phase::Open);
  assert(Wsl::position(report, first.closes()).index == 1);
  assert(Wsl::position(report, last.closes()).phase == Wsl::Phase::Ended);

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
  memset(restored.stops[1].name, 'X', Wsl::NAME);
  assert(!Wsl::valid(restored));
  restored = report;
  restored.stops[0].closeOffset = 900;
  assert(!Wsl::valid(restored));
}
