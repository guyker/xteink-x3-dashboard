#include <cassert>
#include <cstring>
#include "../src/retained_dashboard.h"

int main() {
  Retained::Snapshot snapshot = {};
  assert(!Retained::valid(snapshot));
  snapshot.data.weather.temperature = 23.5f;
  snapshot.data.weather.available = 1;
  strcpy(snapshot.data.feeds[0].headlines[0], "Market news");
  snapshot.checksum = Retained::checksum(snapshot.data);
  snapshot.magic = Retained::MAGIC;
  assert(Retained::valid(snapshot));
  snapshot.data.weather.temperature = 24;
  assert(!Retained::valid(snapshot));
  snapshot.checksum = Retained::checksum(snapshot.data);
  snapshot.magic = 0;
  assert(!Retained::valid(snapshot));
}
