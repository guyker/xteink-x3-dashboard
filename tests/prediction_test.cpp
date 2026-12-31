#include <cassert>
#include <cstring>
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
  const std::string head = R"({"v":2,"generated":1700000000,"mine":1)";
  const std::string first = R"(,"m0_title":"Will rates rise?","m0_venue":1,"m0_topic":3,"m0_bid":8600,"m0_ask":8900,"m0_end":1800000000)";
  const std::string second = R"(,"m1_title":"Will it reach 90?","m1_venue":2,"m1_topic":0,"m1_bid":2700,"m1_ask":3100,"m1_end":1700500000)";
  std::string history = "07d0";
  for (int i = 0; i < 7; i++) history += "ffff";
  history += "222e";
  assert(Prediction::parse((head + first + second + ",\"m1_hist\":\"" + history + "\"}").c_str(),
                           report));
  assert(report.available && report.mine == 1 && report.rows[0].topic == 3 &&
         report.rows[0].end == 1800000000u && !report.rows[0].hasHistory);
  assert(report.rows[1].venue == Prediction::Venue::Kalshi && report.rows[1].ask == 3100);
  assert(report.rows[1].hasHistory && report.rows[1].history[0] == 2000 &&
         report.rows[1].history[1] == Prediction::MISSING && report.rows[1].history[8] == 8750);
  assert(Prediction::midpoint(report.rows[0]) == 8750);

  // Bad histories, topics, missing fields and counts reject the whole digest
  // and keep the previous report.
  assert(!Prediction::parse((head + first + ",\"m0_hist\":\"ffff\"}").c_str(), report));
  assert(!Prediction::parse(
      (head + first + ",\"m0_hist\":\"07d0ffffffffffffffffffffffffffffffff\"}").c_str(), report));
  std::string badTopic = first;
  badTopic.replace(badTopic.find("\"m0_topic\":3"), 12, "\"m0_topic\":6");
  assert(!Prediction::parse((head + badTopic + "}").c_str(), report));
  assert(!Prediction::parse((head + ",\"m0_title\":\"Missing quote\"}").c_str(), report));
  assert(!Prediction::parse((head + first + ",\"m0_why\":3}").c_str(), report));
  assert(!Prediction::parse((head + first + ",\"m0_alt\":\"Hold\"}").c_str(), report));
  assert(!Prediction::parse(R"({"v":2,"generated":1700000000,"mine":5})", report));
  assert(!Prediction::parse(R"({"v":2,"generated":1700000000,"mine":0})", report));
  assert(report.rows[1].hasHistory && report.rows[1].ask == 3100);

  // Optional volume, reason, NEW and one-winner outcomes.
  assert(Prediction::parse((head + first +
                            R"(,"m0_vol":4000000000,"m0_why":1,"m0_new":1,"m0_out":"Hike 25bps","m0_alt":"Hold","m0_altp":950})")
                               .c_str(),
                           report));
  assert(report.rows[0].volume == 4000000000u && report.rows[0].why == Prediction::Why::Move &&
         report.rows[0].isNew == 1 &&
         !strcmp(report.rows[0].out, "Hike 25bps") && !strcmp(report.rows[0].alt, "Hold") &&
         report.rows[0].altPrice == 950);

  // A version 1 digest still parses, without topics, end times or histories.
  Prediction::Report old = {};
  assert(Prediction::parse(
      R"({"v":1,"generated":1700000000,"m0_title":"Old?","m0_venue":1,"m0_bid":10,"m0_ask":30,"history":"07d0"})",
      old));
  assert(old.available && old.mine == 0 && old.rows[0].end == 0 && !old.rows[0].hasHistory);

  Prediction::Snapshot saved = {};
  RetainedValue::save(saved, report);
  assert(RetainedValue::restore(saved, report) && Prediction::valid(report));
  saved.value.rows[0].altPrice = 10001;
  assert(!RetainedValue::restore(saved, report));
  assert(!Prediction::valid(saved.value));
}
