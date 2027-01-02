#include <cassert>
#include "../src/then_here.h"

int main() {
  ThenHere::Report report;
  assert(ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,
    "edition":19520102,"paper":"חרות","headline":"היום בעמוד הראשון","ad":123})", report));
  assert(report.edition == 19520102 && report.ad == 123);
  assert(ThenHere::current(report, report.from));
  assert(!ThenHere::current(report, report.until));
  assert(!ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,
    "edition":19520231,"paper":"חרות","headline":"היום"})", report));
  assert(!ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,
    "edition":19520102,"paper":"חרות","headline":"Invalid!"})", report));
  assert(report.edition == 19520102 && report.ad == 123);
  assert(ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,"edition":0})", report));
  assert(!report.edition && !report.headline[0] && !report.ad);
}
