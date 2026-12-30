#include <cassert>
#include <iostream>
#include <iterator>
#include <string>
#include "../src/tech.h"

int main(int argc, char **) {
  Tech::Report report = {};
  if (argc > 1) {  // Checks a generated digest: tech_test - < tech.json
    const std::string json{std::istreambuf_iterator<char>(std::cin), {}};
    assert(Tech::parse(json.c_str(), report));
    return 0;
  }
  const std::string json =
      R"({"v":1,"generated":1798651331,"ai":1,"mood":4,"ed":"Evening","when":"Wed 19:52",)"
      R"("next":"Thu 07:52","lead_t":"AI power rush","lead":"NRG signs a \"1GW\" deal.","lead_i":7,)"
      R"("d0_t":"glibc root bug","d0":"Patch base images.","d0_i":6,"d0_s":4,)"
      R"("i1":"Intel eyes RosaicLabs","i1_i":2,"i1_s":3,"i2":"Ignored third story","take":"Power is the AI trade."})";
  assert(Tech::parse(json.c_str(), report));
  assert(report.available && report.ai && report.mood == 4 && !strcmp(report.edition, "Evening"));
  assert(!strcmp(report.lead, "NRG signs a \"1GW\" deal.") && report.leadIcon == Tech::Icon::Power);
  assert(report.dev[0].icon == Tech::Icon::Security && report.dev[0].signal == Tech::Signal::Alert);
  assert(!report.dev[1].text[0] && !report.inv[1].title[0]);
  assert(report.inv[1].signal == Tech::Signal::Flat && !strcmp(report.take, "Power is the AI trade."));

  // An AUTO digest has no titles, mood or takeaway.
  Tech::Report minimal = {};
  assert(Tech::parse(R"({"v":1,"generated":5,"lead":"Top headline"})", minimal));
  assert(!minimal.ai && !minimal.mood && !minimal.leadTitle[0]);

  for (const char *bad : {R"({"v":2,"generated":5,"lead":"x"})",
                          R"({"v":1,"generated":5})",
                          R"({"v":1,"generated":5,"lead":"x","mood":6})",
                          R"({"v":1,"generated":5,"lead":"x","lead_i":10})",
                          R"({"v":1,"generated":5,"lead":"x","d0":"y","d0_s":5})",
                          R"({"v":1,"generated":5,"lead":"x","i0":7})",
                          "{\"v\":1,\"generated\":5,\"lead\":\"caf\xC3\xA9\"}"}) {
    Tech::Report rejected = report;
    assert(!Tech::parse(bad, rejected));
    assert(rejected.mood == report.mood);  // A failed parse keeps the previous report.
  }

  Tech::Snapshot saved = {};
  RetainedValue::save(saved, report);
  Tech::Report restored = {};
  assert(RetainedValue::restore(saved, restored) && Tech::valid(restored));
  saved.value.inv[1].icon = static_cast<Tech::Icon>(12);
  assert(!Tech::valid(saved.value));
  saved.value.inv[1].icon = Tech::Icon::None;
  memset(saved.value.take, 'x', Tech::TAKE);
  assert(!Tech::valid(saved.value));
}
