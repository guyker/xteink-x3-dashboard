#include <cassert>
#include <limits>
#include "../src/data_parse.h"

int main() {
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
  assert(!DataParse::arrayNumber("null", 0, value));
  const char *rss = "<rss><title>Channel</title><item><title><![CDATA[A & B]]>"
                    "</title></item><item><title>Second &amp; third</title>"
                    "</item></rss>";
  size_t search = 0, start = 0, end = 0;
  assert(DataParse::rssTitle(rss, search, start, end));
  assert(end - start == 17 && strncmp(rss + start, "<![CDATA[A & B]]>", 17) == 0);
  assert(DataParse::rssTitle(rss, search, start, end));
  assert(end - start == 18 && strncmp(rss + start, "Second &amp; third", 18) == 0);
  assert(!DataParse::rssTitle(rss, search, start, end));
  search = 0;
  assert(!DataParse::rssTitle("<item><title>Incomplete</title>", search, start, end));
  assert(!DataParse::rssTitle("<item></item><title>Outside</title>", search, start, end));
  const char *descriptionFeed =
      "<channel><description>Channel description</description><item>"
      "<title>One</title><description><![CDATA[Summary &amp; text]]>"
      "</description></item><item><title>Two</title></item>";
  search = 0;
  assert(DataParse::rssTitle(descriptionFeed, search, start, end));
  size_t descriptionStart = 0, descriptionEnd = 0;
  assert(DataParse::rssDescription(descriptionFeed, 0, search, descriptionStart,
                                   descriptionEnd));
  assert(strncmp(descriptionFeed + descriptionStart, "<![CDATA[Summary", 16) == 0);
  size_t secondItem = search;
  assert(DataParse::rssTitle(descriptionFeed, search, start, end));
  assert(!DataParse::rssDescription(descriptionFeed, secondItem, search,
                                    descriptionStart, descriptionEnd));
}
