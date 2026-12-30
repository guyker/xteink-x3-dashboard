#include <cassert>
#include <cstring>
#include "../src/surf.h"

using namespace Surf;

static const char *DIGEST =
    "{\"v\":1,\"generated\":1798305408,\"place\":\"HILTON\",\"start\":1798304400,"
    "\"h\":\"62,64,-1,4000,70\",\"sh\":\"48,-1,5,3001,200\",\"p\":\"5,6,x\","
    "\"ws\":\"3,12\",\"wd\":\"90,400\","
    "\"cc\":\"0,100,-1,101\","
    "\"cl\":\"1,3,4,5\","
    "\"sd\":\"270,360,361\",\"wg\":\"0,31,-1,301\","
    "\"sun\":\"1798259973,1798296174,1798346394,1798382609,5,1\","
    "\"more\":2,\"src\":\"Open-Meteo\","
    "\"i1\":\"surface.clean|Clean|Wind 3 km/h\",\"i2\":\"wind.offshore|Offshore|E 9 km/h\","
    "\"i3\":\"water|Water|20^C 3/2\",\"i4\":\"!rip|Rip risk|Moderate\","
    "\"i5\":\"future.icon|Something new|Value that is far too long\","
    "\"s1\":\"Pipeline, Oahu|3.3 m  11 s|cross  07:16\",\"s2\":\"broken\"}";

static void testForecastSummary() {
  Report r;
  assert(parse("{\"v\":1,\"place\":\"HILTON\",\"start\":3600,"
               "\"h\":\"62,105,4,-1,-1,80\",\"ws\":\"12,20,0,9,-1,-1\","
               "\"wd\":\"90,315,-1,0,-1,-1\",\"i1\":\"surface.choppy|Choppy|30 km/h\"}", r));
  auto expect = [&](int64_t now, const char *expected) {
    char text[64];
    forecastSummary(r, now, text, sizeof(text));
    assert(!strcmp(text, expected));
  };
  expect(7199, "0.6 m waves, 12 km/h offshore");
  expect(7200, "1.1 m waves, 20 km/h onshore");
  expect(10800, "<0.1 m waves, calm wind");
  expect(14400, "Wind 9 km/h cross-shore");
  expect(18000, "Current forecast unavailable");
  expect(21600, "0.8 m waves");
  expect(25200, "Current forecast unavailable");
  expect(0, "Current forecast unavailable");
  r.direction[0] = -1;
  expect(3600, "0.6 m waves, wind 12 km/h");
  strcpy(r.place, "OTHER");
  r.direction[0] = 90;
  expect(3600, "0.6 m waves, E wind 12 km/h");
}

int main() {
  testForecastSummary();
  Report r;
  assert(parse(DIGEST, r) && r.available);
  assert(r.generated == 1798305408 && r.start == 1798304400 && !strcmp(r.place, "HILTON"));
  // Missing and out-of-range values become -1; the rest stay -1.
  assert(r.hours == 5 && r.height[0] == 62 && r.height[2] == -1 && r.height[3] == -1);
  assert(r.period[0] == 5 && r.period[1] == 6 && r.period[2] == -1);
  char swell[40];
  assert(primarySwellSummary(r, r.start, swell, sizeof(swell)) &&
         !strcmp(swell, "Primary swell 0.5 m / 5 s"));
  assert(!primarySwellSummary(r, r.start + 3600, swell, sizeof(swell)));
  assert(primarySwellSummary(r, r.start + 2 * 3600, swell, sizeof(swell)) &&
         !strcmp(swell, "Primary swell <0.1 m"));
  assert(!primarySwellSummary(r, r.start + 3 * 3600, swell, sizeof(swell)));
  assert(!primarySwellSummary(r, r.start + 4 * 3600, swell, sizeof(swell)));
  assert(r.wind[1] == 12 && r.wind[2] == -1 && r.direction[0] == 90 && r.direction[1] == -1);
  assert(r.cloud[0] == 0 && r.cloud[1] == 100 && r.cloud[2] == -1 &&
         r.cloud[3] == -1 && r.cloud[4] == -1);
  assert(r.swellDirection[0] == 270 && r.swellDirection[1] == 360 &&
         r.swellDirection[2] == -1 && r.gust[1] == 31 && r.gust[3] == -1);
  assert(r.cloudLayer[0] == CloudLayer::Low && r.cloudLayer[1] == CloudLayer::High &&
         r.cloudLayer[2] == CloudLayer::Mixed && r.cloudLayer[3] == CloudLayer::Unknown);
  Report legacy;
  assert(parse("{\"v\":1,\"start\":1,\"h\":\"62\",\"i4\":\"!shark|Sharks|At Hadera\"}",
               legacy) && legacy.cloud[0] == -1);
  assert(legacy.slots[3].icon == Icon::None && !legacy.slots[3].alert &&
         !legacy.slots[3].label[0] && !legacy.slots[3].value[0]);
  assert(legacy.swellDirection[0] == -1 && legacy.gust[0] == -1);
  assert(!primarySwellSummary(legacy, legacy.start, swell, sizeof(swell)));
  assert(legacy.cloudLayer[0] == CloudLayer::Unknown);
  // Only ordered sunrise/sunset pairs are kept.
  assert(r.sunCount == 2 && r.suns[3] == 1798382609);
  assert(r.slots[0].icon == Icon::SurfaceClean && !r.slots[0].alert);
  assert(r.slots[3].icon == Icon::Rip && r.slots[3].alert && !strcmp(r.slots[3].value, "Moderate"));
  assert(!strcmp(r.slots[2].value, "20^C 3/2"));
  // Unknown ids draw no icon; long text is cut to the field size.
  assert(r.slots[4].icon == Icon::None && strlen(r.slots[4].value) == VALUE - 1);
  // A malformed spot is skipped.
  assert(r.spotCount == 1 && !strcmp(r.spots[0].name, "Pipeline, Oahu") &&
         !strcmp(r.spots[0].note, "cross  07:16") && !r.spots[1].name[0]);
  assert(r.more == 2);

  // The hour shown first follows the clock.
  assert(firstHour(r, 0) == 0 && firstHour(r, r.start - 10) == 0);
  assert(firstHour(r, r.start + 3599) == 0 && firstHour(r, r.start + 2 * 3600 + 5) == 2);

  // Version, start and heights are required.
  assert(!parse("{\"v\":2,\"start\":1,\"h\":\"1\"}", r));
  assert(!parse("{\"v\":1,\"h\":\"1\"}", r));
  assert(!parse("{\"v\":1,\"start\":1}", r));
  assert(!parse("{\"v\":1,\"start\":1,\"h\":\"x\"}", r));
  assert(r.generated == 1798305408);  // A rejected digest leaves the report alone.

  // Every icon id round-trips.
  for (uint8_t i = 1; i < static_cast<uint8_t>(Icon::Count); i++)
    assert(iconOf(ICON_IDS[i]) == static_cast<Icon>(i));

  // The retained copy survives a round trip and rejects corruption.
  Snapshot snapshot;
  save(snapshot, r);
  Report restored = {};
  assert(restore(snapshot, restored) && restored.hours == r.hours &&
         restored.slots[3].icon == Icon::Rip && restored.cloud[1] == 100 &&
         restored.swellDirection[0] == 270 && restored.gust[1] == 31 &&
         restored.cloudLayer[1] == CloudLayer::High && restored.swellHeight[0] == 48);
  snapshot.report.height[0]++;
  assert(!restore(snapshot, restored));
  save(snapshot, r);
  snapshot.report.slots[0].icon = Icon::Count;
  snapshot.checksum = checksum(snapshot.report);
  assert(!restore(snapshot, restored));
  save(snapshot, r);
  snapshot.magic = 0;
  assert(!restore(snapshot, restored));

  assert(stale(0, 0, 0) && stale(10 * 3600 + 1, 3600, 0) && !stale(4 * 3600, 3600, 0));
  assert(stale(4 * 3600, 3600, 1));  // A digest unchanged since its build ages from it.
}
