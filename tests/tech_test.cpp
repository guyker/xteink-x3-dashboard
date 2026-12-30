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
      R"("s1":"Intel eyes RosaicLabs","s1_i":2,"s1_s":3,"s2":"Ignored third story","take":"Power is the AI trade.",)"
      R"("lead_n":3,"lead_p":1798644131,"lead_w":1,"s0_n":1,"s0_p":1798650000,"s0_w":0,"s1_w":1,)"
      R"("ev":"CES","ev_d":6,"wk":1,"w0":"AI power rush","w0_d":"Thu AM","w0_m":4,"w1":"glibc bug"})";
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

  assert(report.leadRun == 3 && report.leadWatch == 1 && report.leadPublished == 1798644131u);
  assert(report.story[0].run == 1 && report.story[0].published == 1798650000u && !report.story[0].watch);
  assert(report.story[1].watch == 1 && !report.story[1].run && !report.story[1].published);
  assert(!strcmp(report.event, "CES") && report.eventDays == 6 && report.weekly == 1);
  assert(!strcmp(report.week[0].title, "AI power rush") && !strcmp(report.week[0].day, "Thu AM"));
  assert(report.week[0].mood == 4 && !strcmp(report.week[1].title, "glibc bug") && !report.week[2].title[0]);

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
                          R"({"v":1,"generated":5,"lead":"x","lead_n":11})",
                          R"({"v":1,"generated":5,"lead":"x","s0":"y","s0_w":2})",
                          R"({"v":1,"generated":5,"lead":"x","lead_p":-1})",
                          R"({"v":1,"generated":5,"lead":"x","ev":"CES","ev_d":100})",
                          R"({"v":1,"generated":5,"lead":"x","w0":"y","w0_m":6})",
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
  saved.value.take[0] = '\0';
  saved.value.week[4].mood = 6;
  assert(!Tech::valid(saved.value));
}
