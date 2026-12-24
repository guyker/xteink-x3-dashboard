#include <cassert>
#include "../src/news_text.h"
#include "../src/hebrew_font.h"

int main() {
  const char cdata[] = "<![CDATA[Headline & more]]>";
  size_t start = 0, end = 0;
  assert(NewsText::cdataBounds(cdata, sizeof(cdata) - 1, start, end));
  assert(start == 9 && end - start == 15);
  assert(!NewsText::cdataBounds("plain", 5, start, end));
  assert(!NewsText::cdataBounds("<![CDATA[broken", 15, start, end));
  uint32_t entity = 0;
  size_t consumed = 0;
  assert(NewsText::xmlEntity("&#x2019;", 8, entity, consumed));
  assert(entity == 0x2019 && consumed == 8);
  assert(NewsText::xmlEntity("&#8217;", 7, entity, consumed));
  assert(entity == 0x2019 && consumed == 7);
  assert(NewsText::xmlEntity("&amp;#39;", 9, entity, consumed));
  assert(entity == '&' && consumed == 5);
  assert(!NewsText::xmlEntity("&#xD800;", 8, entity, consumed));
  assert(!NewsText::xmlEntity("&#999999999999;", 15, entity, consumed));
  assert(!NewsText::xmlEntity("&#xzz;", 6, entity, consumed));
  char summary[80];
  NewsText::plainText("<div><img src='x'></div>Hello&nbsp;<b>world</b> &amp; more",
                      summary, sizeof(summary));
  assert(strcmp(summary, "Hello world & more") == 0);
  char shortSummary[4];
  NewsText::plainText("a\xD7\x90\xD7\x91", shortSummary, sizeof(shortSummary));
  assert(strcmp(shortSummary, "a\xD7\x90") == 0);
  const uint16_t market[] = {'N','A','S','D','A','Q',' ','1','0','0',')'};
  assert(NewsText::ltrRunEnd(market, 0, 11) == 10);
  const uint16_t price[] = {'-','1',',','2','3','4','.','5','0','%'};
  assert(NewsText::ltrRunEnd(price, 0, 10) == 10);
  const uint16_t hebrew[] = {0x05E9, 0x05DC, 0x05D5, 0x05DD, ':'};
  assert(NewsText::ltrRunEnd(hebrew, 0, 5) == 0);
  assert(NewsText::displayPunctuation('(') == ')');
  assert(NewsText::displayPunctuation(')') == '(');
  assert(NewsText::displayPunctuation(0x05F4) == '"');
  assert(NewsText::isControl(0x200F));
  assert(NewsText::isCombiningMark(0x05B0));
  assert(!NewsText::isCombiningMark(0x05BE));
  const HebrewGlyph &yod = HEBREW_GLYPHS[0x05D9 - 0x05D0];
  const HebrewGlyph &finalNun = HEBREW_GLYPHS[0x05DF - 0x05D0];
  assert(yod.rows[5] != 0);
  assert(yod.rows[18] == 0);
  assert(finalNun.rows[18] != 0);
}
