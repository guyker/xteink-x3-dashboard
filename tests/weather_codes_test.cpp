#include <cassert>
#include <cstring>
#include "../src/weather_codes.h"

int main() {
  using namespace WeatherCodes;
  assert(strcmp(description(97), "Heavy thunderstorm") == 0);
  assert(lookup(97)->family == Family::Thunderstorm);
  assert(lookup(97)->severity == Severity::Heavy);
  assert(lookup(96)->hail == Hail::Light && lookup(99)->hail == Hail::Heavy);
  assert(strcmp(description(56), "Light freezing drizzle") == 0);
  assert(lookup(56)->family == Family::Drizzle && lookup(56)->freezing);
  assert(lookup(82)->family == Family::RainShowers);
  assert(lookup(77)->family == Family::SnowGrains);
  assert(lookup(86)->family == Family::SnowShowers);
  assert(!lookup(98) && !lookup(97.5f) && !lookup(NAN));
}
