#include <cassert>
#include <cstring>
#include "../src/outdoor_activity.h"

using namespace OutdoorActivity;

int main() {
  const Sample dry = {20, 8, 0, 0};
  const auto evaluate = [](const Window &window) { return assess(window, 18, 18, 2, 0, 1); };

  Window exact("2026-12-24T20:00");
  exact.add("2026-12-24T20:00", {20, 8, 100, 95});
  exact.add("2026-12-24T21:00", dry);
  exact.add("2026-12-24T22:00", {40, 90, 100, 95});
  assert(evaluate(exact).status == Status::Go);
  assert(evaluate(exact).rainChance == 0);
  assert(evaluate(exact).peakWind == 8);
  assert(evaluate(exact).temperatureTag == TemperatureTag::None);
  assert(assess(exact, 14, 14, 2, 0, 1).status == Status::Layer);
  assert(assess(exact, 15, 15, 2, 0, 1).temperatureTag == TemperatureTag::Chilly);
  assert(assess(exact, 32, 32, 2, 0, 1).status == Status::Go);
  assert(assess(exact, 32, 32, 2, 0, 1).temperatureTag == TemperatureTag::Warm);
  assert(assess(exact, 35, 35, 2, 0, 1).temperatureTag == TemperatureTag::Hot);
  assert(assess(exact, 35.9f, 35.9f, 2, 0, 1).status == Status::Go);
  assert(assess(exact, 36, 36, 2, 0, 1).status == Status::Heat);
  // The tag uses current feels-like, not air temperature or the hourly forecast.
  assert(assess(exact, 32, 30, 2, 0, 1).temperatureTag == TemperatureTag::Warm);
  assert(assess(exact, 30, 35, 2, 0, 1).temperatureTag == TemperatureTag::Hot);
  assert(assess(exact, 17, 19, 2, 0, 1).temperatureTag == TemperatureTag::None);
  assert(assess(exact, 18, 15, 2, 0, 1).temperatureTag == TemperatureTag::Chilly);
  assert(temperatureTag(-0.1f) == TemperatureTag::Freezing);
  assert(temperatureTag(0) == TemperatureTag::Freezing);
  assert(temperatureTag(0.1f) == TemperatureTag::Cold);
  assert(temperatureTag(9.9f) == TemperatureTag::Cold);
  assert(temperatureTag(10) == TemperatureTag::Chilly);
  assert(temperatureTag(15) == TemperatureTag::Chilly);
  assert(temperatureTag(15.1f) == TemperatureTag::None);
  assert(temperatureTag(25.9f) == TemperatureTag::None);
  assert(temperatureTag(26) == TemperatureTag::Warm);
  assert(temperatureTag(34.9f) == TemperatureTag::Warm);
  assert(temperatureTag(35) == TemperatureTag::Hot);
  assert(temperatureTag(39.9f) == TemperatureTag::Hot);
  assert(temperatureTag(40) == TemperatureTag::ExtremeHeat);
  assert(temperatureTag(45) == TemperatureTag::ExtremeHeat);
  assert(assess(exact, 30, 40, 2, 0, 1).status == Status::Heat);
  assert(assess(exact, 30, 40, 2, 0, 1).temperatureTag == TemperatureTag::ExtremeHeat);
  assert(temperatureTag(NAN) == TemperatureTag::None);
  assert(tagRepeatsStatus(Status::Layer, TemperatureTag::Chilly));
  assert(tagRepeatsStatus(Status::Layer, TemperatureTag::Freezing));
  assert(!tagRepeatsStatus(Status::Rain, TemperatureTag::Chilly));
  assert(tagRepeatsStatus(Status::Heat, TemperatureTag::Hot));
  assert(!tagRepeatsStatus(Status::Go, TemperatureTag::Warm));
  assert(!tagRepeatsStatus(Status::Layer, TemperatureTag::Hot));
  assert(!tagRepeatsStatus(Status::Heat, TemperatureTag::None));
  assert(dustyAt("2026-12-24T20:59", "2026-12-24T20:00", 50));
  assert(!dustyAt("2026-12-24T21:00", "2026-12-24T20:00", 50));
  assert(!dustyAt("2026-12-24T20:00", "2026-12-24T21:00", 50));
  assert(!dustyAt("2026-12-24T20:00", "2026-12-24T20:00", 49.9f));
  assert(!dustIsCurrent("2026-12-24T20:00", "bad", NAN));
  assert(assess(exact, NAN, 18, 2, 0, 1).status == Status::Unavailable);
  assert(assess(exact, 18, 18, 30, 0, 1).status == Status::Wind);
  assert(assess(exact, 18, 18, 2, 0.1f, 1).wetNow);
  assert(assess(exact, 18, 18, 2, 0.1f, 1).status == Status::Rain);
  Outlook combined = assess(exact, 35, 35, 2, 0.1f, 1);
  combined.dusty = dustyAt("2026-12-24T20:30", "2026-12-24T20:00", 55);
  assert(combined.temperatureTag == TemperatureTag::Hot && combined.wetNow && combined.dusty);
  assert(assess(exact, 35, 35, 30, 0.1f, 95).status == Status::Storm);
  assert(assess(exact, 18, 18, 2, 0, 97).status == Status::Storm);
  const Outlook fog = assess(exact, 18, 18, 2, 0, 45);
  assert(fog.status == Status::Unavailable && fog.snowOrFog && hasCoveredHour(fog));
  assert(fog.rainChance == 0 && fog.peakWind == 8);

  // A rolling hour straddles two rain-probability buckets, even at midnight.
  Window midnight("2026-12-31T23:30");
  char range[12];
  windowText(midnight.start, range);
  assert(strcmp(range, "23:30-00:30") == 0);
  windowText(-1, range);
  assert(range[0] == '\0');
  assert(exact.bucketIndex(minuteOf("2026-12-24T22:00")) == -1);
  assert(midnight.bucketIndex(minuteOf("2027-01-01T01:00")) == 1);
  midnight.add("2026-12-31T23:00", {20, 8, 100, 95});
  midnight.add("2027-01-01T00:00", dry);
  assert(evaluate(midnight).status == Status::Unavailable);
  midnight.add("2027-01-01T01:00", {20, 20, 70, 0});
  assert(evaluate(midnight).status == Status::Rain);
  assert(evaluate(midnight).rainChance == 70);
  assert(!evaluate(midnight).wetNow);
  assert(evaluate(midnight).peakWind == 14);

  Window hot("2026-12-24T20:30");
  hot.add("2026-12-24T21:00", {29, 8, 0, 0});
  hot.add("2026-12-24T22:00", {44, 8, 0, 0});
  assert(evaluate(hot).status == Status::Heat);
  assert(evaluate(hot).temperatureTag == TemperatureTag::None);

  Window stormAtEnd("2026-12-24T20:55");
  stormAtEnd.add("2026-12-24T21:00", dry);
  stormAtEnd.add("2026-12-24T22:00", {20, 8, 0, 97});
  assert(evaluate(stormAtEnd).status == Status::Storm);

  Window stormAhead("2026-12-24T20:00");
  stormAhead.add("2026-12-24T21:00", {20, 8, 0, 96});
  assert(evaluate(stormAhead).status == Status::Storm);
  stormAhead.add("2026-12-24T21:00", dry);
  assert(evaluate(stormAhead).status == Status::Unavailable);

  Window missing("2024-02-29T23:15");
  missing.add("2024-03-01T00:00", {20, 8, NAN, 0});
  missing.add("2024-03-01T01:00", dry);
  assert(evaluate(missing).status == Status::Unavailable);
  assert(!hasCoveredHour(evaluate(missing)));
  assert(minuteOf("2024-03-01T00:00") - minuteOf("2024-02-29T23:15") == 45);
  assert(minuteOf("2026-02-29T10:00") == -1);
  assert(minuteOf("2026-12-24T24:00") == -1);
  assert(minuteOf("2026-12-24T20:00Z") == -1);
}
