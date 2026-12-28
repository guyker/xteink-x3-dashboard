#include <cassert>
#include <iostream>
#include <iterator>
#include <string>
#include "../src/prediction.h"

int main(int argc, char **) {
  Prediction::Report report = {};
  if (argc > 1) {
    const std::string json{std::istreambuf_iterator<char>(std::cin), {}};
    assert(Prediction::parse(json.c_str(), report));
    return 0;
  }
  const std::string hero = R"({"v":1,"generated":1700000000,"m0_title":"Will rates rise?","m0_venue":1,"m0_bid":8600,"m0_ask":8900)";
  const std::string watch = R"(,"m1_title":"Will it reach 90?","m1_venue":2,"m1_bid":2700,"m1_ask":3100)";
  assert(Prediction::parse((hero + "}").c_str(), report));
  assert(report.available && !report.hasHistory && report.rows[0].bid == 8600);
  std::string history = "07d0";
  for (int i = 0; i < 23; i++) history += "ffff";
  history += "222e";
  assert(Prediction::parse((hero + watch + ",\"history\":\"" + history + "\"}").c_str(), report));
  assert(report.rows[1].venue == Prediction::Venue::Kalshi && report.rows[1].ask == 3100);
  assert(report.hasHistory && report.history[0] == 2000 &&
         report.history[1] == Prediction::MISSING && report.history[24] == 8750);

  assert(!Prediction::parse((hero + ",\"history\":\"ffff\"}").c_str(), report));
  assert(!Prediction::parse((hero + ",\"history\":\"ffff" + history + "\"}").c_str(), report));
  assert(!Prediction::parse((hero + ",\"m1_title\":\"Missing quote\"}").c_str(), report));
  assert(!Prediction::parse(R"({"v":1,"generated":1700000000})", report));
  assert(report.hasHistory && report.rows[1].ask == 3100);
  Prediction::Snapshot saved = {};
  RetainedValue::save(saved, report);
  assert(RetainedValue::restore(saved, report) && Prediction::valid(report));
  saved.value.history[1] = 10001;
  assert(!RetainedValue::restore(saved, report));
  assert(!Prediction::valid(saved.value));
}
