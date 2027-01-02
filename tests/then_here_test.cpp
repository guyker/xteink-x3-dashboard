#include <cassert>
#include "../src/then_here.h"

using ThenHere::Section;

int main() {
  static ThenHere::Report report;
  // A pre-Gazette digest (extra keys ignored) is a newspaper-only edition.
  assert(ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,
    "edition":19520102,"paper":"חרות","headline":"היום בעמוד הראשון","ad":123,
    "more1":"כותרת נוספת"})", report));
  assert(report.edition == 19520102 && !report.summary[0] && !strcmp(report.order, "n"));
  assert(ThenHere::current(report, report.from));
  assert(!ThenHere::current(report, report.until));
  // An old-format edition must not block a same-day Gazette upgrade.
  assert(ThenHere::needsRefresh(report, report.from, false));
  assert(!ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,
    "edition":19520231,"paper":"חרות","headline":"היום"})", report));
  assert(!ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,
    "edition":19520102,"paper":"חרות","headline":"Invalid!"})", report));

  // The Gazette, as tools/then_here_digest.py publishes it.
  assert(ThenHere::parse(R"j({"v":1,"generated":1798902265,"edition":19520102,
    "from":1798840800,"until":1798927200,"day":"2 בינואר","paper":"חרות",
    "headline":"התנגדות למגעים עם גרמניה על השילומים",
    "summary":"חרות הציב בראש העמוד את התנגדותו למגעים עם גרמניה המערבית על פיצויים בעקבות השואה. העיתון טען שהממשלה זקוקה לכסף כדי להחזיק מעמד.",
    "photo":3222376083,"p_cap":"מנחם בגין נואם בהפגנה נגד המשא ומתן עם גרמניה, תל אביב, 25.2.1952",
    "p_credit":"צילום: הנס פין, לע״מ","fallback":0,
    "w0_y":1927,"w0":"פטירת אשר צבי גינצברג (אחד העם), סופר ומנהיג ציוני",
    "w1_y":1971,"w1":"רצח ילדי משפחת ארויו - פיגוע טרור בעזה בו נרצחו שני ילדים ישראלים",
    "w3_y":2024,"w3":"נהרג סאלח אל-עארורי, בתקיפת מל״ט ישראלי בביירות","w_rev":44403270,
    "k0_y":1961,"k0":"חוק הפעלת רכב (מנועים ודלק)","k0_n":4,
    "k1_y":1991,"k1":"חוק היטלי סחר ואמצעי הגנה","order":"wnpk"})j", report));
  assert(report.photo == 3222376083U && report.knesset == 4 && report.wikiYear[0] == 1927);
  assert(report.wikiYear[3] == 2024 && !report.wiki[1][0] && report.lawYear[1] == 1991);
  assert(!strcmp(report.day, "2 בינואר") && !strcmp(report.order, "wnpk"));
  assert(!ThenHere::needsRefresh(report, report.from, false));
  assert(ThenHere::needsRefresh(report, report.from, true));
  assert(ThenHere::needsRefresh(report, report.until, false));
  Section list[ThenHere::SECTIONS];
  assert(ThenHere::sections(report, true, list) == 4 && list[0] == Section::Wikipedia &&
         list[2] == Section::Photo && list[3] == Section::Knesset);
  // A photo whose bitmap didn't arrive is left out.
  assert(ThenHere::sections(report, false, list) == 3 && list[2] == Section::Knesset);

  // A row's year and text go together; order letters are known and unique.
  static ThenHere::Report bad;
  assert(!ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,"edition":0,
    "w0_y":1927})", bad));
  assert(!ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,"edition":0,
    "w0_y":1927,"w0":"אירוע","order":"ww"})", bad));
  assert(!ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,"edition":0,
    "order":"x"})", bad));
  // Sections without an edition; an empty day has nothing to show.
  assert(ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,"edition":0,
    "k0_y":1936,"k0":"פקודת העיריות","order":"k"})", bad));
  assert(!bad.knesset && ThenHere::sections(bad, true, list) == 1 && list[0] == Section::Knesset);
  assert(ThenHere::parse(R"({"v":1,"from":1798840800,"until":1798927200,"edition":0})", bad));
  assert(!ThenHere::sections(bad, true, list));

  // The day from 06:00 to 22:00 is split evenly; nights keep the ends.
  assert(ThenHere::slot(12 * 60, 1) == 0 && ThenHere::slot(3 * 60, 4) == 0);
  assert(ThenHere::slot(9 * 60 + 59, 4) == 0 && ThenHere::slot(10 * 60, 4) == 1);
  assert(ThenHere::slot(21 * 60 + 59, 4) == 3 && ThenHere::slot(23 * 60, 4) == 3);
  assert(ThenHere::slot(14 * 60, 3) == 1);

  char years[16];
  ThenHere::yearsText(1, years);
  assert(!strcmp(years, "שנה"));
  ThenHere::yearsText(5, years);
  assert(!strcmp(years, "5 שנים"));
  ThenHere::yearsText(75, years);
  assert(!strcmp(years, "75 שנה"));

  static uint8_t bitmap[ThenHere::PHOTO_BYTES];
  assert(ThenHere::photoId(bitmap) != 0);
  const uint32_t empty = ThenHere::photoId(bitmap);
  bitmap[100] = 1;
  assert(ThenHere::photoId(bitmap) != empty);
}
