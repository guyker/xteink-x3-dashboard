#include <cassert>
#include <limits>
#include "../src/data_parse.h"

int main() {
  assert(DataParse::weekday("2026-12-24T15:00") == 4);
  assert(DataParse::weekday("2024-02-29") == 4);
  assert(DataParse::weekday("2027-01-03") == 0);
  assert(DataParse::weekday("2026-13-01") == -1);
  assert(DataParse::weekday("2026/12/24") == -1);
  assert(DataParse::weekday("") == -1);

  assert(strcmp(DataParse::windDirectionName(-90), "--") == 0);
  assert(strcmp(DataParse::windDirectionName(361), "--") == 0);
  assert(strcmp(DataParse::windDirectionName(std::numeric_limits<float>::quiet_NaN()), "--") == 0);
  assert(strcmp(DataParse::windDirectionName(std::numeric_limits<float>::infinity()), "--") == 0);
  assert(strcmp(DataParse::windDirectionName(90), "E") == 0);
  assert(strcmp(DataParse::windDirectionName(360), "N") == 0);

  float value = 0;
  const char *numbers = "[ 1.5, null, -2.25, 4e1 ]";
  assert(DataParse::arrayNumber(numbers, 0, value) && value == 1.5f);
  assert(!DataParse::arrayNumber(numbers, 1, value));
  assert(DataParse::arrayNumber(numbers, 2, value) && value == -2.25f);
  assert(DataParse::arrayNumber(numbers, 3, value) && value == 40);
  assert(!DataParse::arrayNumber(numbers, 4, value));
  assert(!DataParse::arrayNumber("[1, 2", 1, value));
  assert(!DataParse::arrayNumber("[1oops]", 0, value));
  assert(!DataParse::arrayNumber("[NaN]", 0, value));
  assert(!DataParse::arrayNumber("[1e40]", 0, value));
  assert(!DataParse::arrayNumber("[0x1p2]", 0, value));
  assert(!DataParse::arrayNumber("[1}, 2]", 0, value));
  assert(!DataParse::arrayNumber("null", 0, value));
  assert(DataParse::number(" -2.5e1 }", value) && value == -25);
  assert(!DataParse::number("1e, \"next\":2", value));
  assert(!DataParse::number("1e40}", value));
  assert(!DataParse::number("-inf}", value));
}
