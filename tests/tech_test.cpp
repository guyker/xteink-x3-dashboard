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
      R"("next":"Thu 07:52","lead_t":"AI power rush","lead":"NRG signs a \"1GW\" deal.","lead_i":7,"lead_l":2,"lead_c":"6 reports","mh":"2343",)"
      R"("s0_t":"glibc root bug","s0":"Patch base images.","s0_i":6,"s0_s":4,"s0_l":1,"s0_c":"1315 HN pts",)"
      R"("s1":"Intel eyes RosaicLabs","s1_i":2,"s1_s":3,"s2":"Ignored third story","take":"Power is the AI trade."})";
  assert(Tech::parse(json.c_str(), report));
  assert(report.available && report.ai && report.mood == 4 && !strcmp(report.edition, "Evening"));
  assert(!strcmp(report.lead, "NRG signs a \"1GW\" deal.") && report.leadIcon == Tech::Icon::Power &&
         report.leadLens == Tech::Lens::Money);
  assert(!strcmp(report.leadCover, "6 reports") && !strcmp(report.moods, "2343"));
  assert(!strcmp(report.story[0].cover, "1315 HN pts") && !report.story[1].cover[0]);
  assert(report.story[0].icon == Tech::Icon::Security && report.story[0].signal == Tech::Signal::Alert);
  assert(report.story[0].lens == Tech::Lens::Dev && report.story[1].lens == Tech::Lens::None);
  assert(!strcmp(report.story[1].text, "Intel eyes RosaicLabs") && !report.story[1].title[0]);
  assert(report.story[1].signal == Tech::Signal::Flat && !strcmp(report.take, "Power is the AI trade."));

  // An AUTO digest has no titles, mood or takeaway.
  Tech::Report minimal = {};
  assert(Tech::parse(R"({"v":1,"generated":5,"lead":"Top headline"})", minimal));
  assert(!minimal.ai && !minimal.mood && !minimal.leadTitle[0]);

  for (const char *bad : {R"({"v":2,"generated":5,"lead":"x"})",
                          R"({"v":1,"generated":5})",
                          R"({"v":1,"generated":5,"lead":"x","mood":6})",
                          R"({"v":1,"generated":5,"lead":"x","lead_i":11})",
                          R"({"v":1,"generated":5,"lead":"x","s1":"y","s1_l":4})",
                          R"({"v":1,"generated":5,"lead":"x","mh":"2602"})",
                          R"({"v":1,"generated":5,"lead":"x","s0":"y","s0_s":5})",
                          R"({"v":1,"generated":5,"lead":"x","s0":7})",
                          "{\"v\":1,\"generated\":5,\"lead\":\"caf\xC3\xA9\"}"}) {
    Tech::Report rejected = report;
    assert(!Tech::parse(bad, rejected));
    assert(rejected.mood == report.mood);  // A failed parse keeps the previous report.
  }

  Tech::Snapshot saved = {};
  RetainedValue::save(saved, report);
  Tech::Report restored = {};
  assert(RetainedValue::restore(saved, restored) && Tech::valid(restored));
  saved.value.story[1].icon = static_cast<Tech::Icon>(12);
  assert(!Tech::valid(saved.value));
  saved.value.story[1].icon = Tech::Icon::None;
  memset(saved.value.take, 'x', Tech::TAKE);
  assert(!Tech::valid(saved.value));
}
