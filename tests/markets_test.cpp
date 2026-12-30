#include <cassert>
#include <iostream>
#include <iterator>
#include <string>
#include "../src/markets.h"

int main(int argc, char **) {
  Markets::Report report = {};
  if (argc > 1) {  // Checks a generated digest: markets_test - < markets.json
    const std::string json{std::istreambuf_iterator<char>(std::cin), {}};
    assert(Markets::parse(json.c_str(), report));
    return 0;
  }
  const std::string base = R"({"v":1,"generated":1798637124,"edition":2,"ai":1,"tone":"RATES UP",)"
                           R"("when":"Wed 21:52","next":"Thu 07:52","head":"10-year \"up\" to 5.07%")";
  const std::string bullet = R"(,"b0_cat":1,"b0":"10-year 5.07%, +3 bp.","b3_cat":7,"b3":"Next: BoI")";
  const std::string tile = R"(,"t0_label":"US 10Y","t0_val":"5.07%","t0_note":"+3 bp  Dec 29",)"
                           R"("t0_old":0,"t0_spark":"0012445599","t3_label":"BRENT","t3_val":"$93.05",)"
                           R"("t3_note":"Dec 22  OLD","t3_old":1,"t3_spark":"","t4_label":"BITCOIN",)"
                           R"("t4_val":"$48,634","t4_ai":1)";
  assert(Markets::parse((base + bullet + tile + "}").c_str(), report));
  assert(report.available && report.ai && report.edition == Markets::Edition::Evening);
  assert(!strcmp(report.head, "10-year \"up\" to 5.07%") && !strcmp(report.next, "Thu 07:52"));
  assert(report.bullets[0].category == Markets::Category::Rates && !report.bullets[1].text[0]);
  assert(report.bullets[3].category == Markets::Category::Next);
  assert(report.tiles[0].points == 5 && report.tiles[0].spark[4] == 99);
  assert(report.tiles[3].old && !report.tiles[3].points && !report.tiles[3].ai);
  assert(report.tiles[4].ai && !strcmp(report.tiles[4].label, "BITCOIN"));

  // An older digest without the optional keys still parses.
  Markets::Report minimal = {};
  assert(Markets::parse(R"({"v":1,"generated":5,"head":"Rates flat"})", minimal));
  assert(minimal.edition == Markets::Edition::Morning && !minimal.ai);

  for (const char *bad : {R"({"v":2,"generated":5,"head":"x"})",
                          R"({"v":1,"generated":5,"head":"x","edition":4})",
                          R"({"v":1,"generated":5,"head":"x","b0":"y","b0_cat":12})",
                          R"({"v":1,"generated":5,"head":"x","t0_label":"A","t0_val":"1","t0_ai":2})",
                          R"({"v":1,"generated":5,"head":"x","t0_label":"A","t0_val":"1","t0_spark":"123"})",
                          R"({"v":1,"generated":5,"head":"x","t0_label":"A","t0_val":"1","t0_spark":"05"})",
                          "{\"v\":1,\"generated\":5,\"head\":\"caf\xC3\xA9\"}",
                          R"({"v":1,"generated":5})"}) {
    Markets::Report rejected = report;
    assert(!Markets::parse(bad, rejected));
    assert(rejected.ai == report.ai);  // A failed parse keeps the previous report.
  }

  Markets::Snapshot saved = {};
  RetainedValue::save(saved, report);
  Markets::Report restored = {};
  assert(RetainedValue::restore(saved, restored) && Markets::valid(restored));
  saved.value.tiles[0].spark[0] = 100;
  assert(!Markets::valid(saved.value));
  saved.value.tiles[0].spark[0] = 0;
  memset(saved.value.head, 'x', Markets::HEAD);
  assert(!Markets::valid(saved.value));
}
