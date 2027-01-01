#include <cassert>
#include <cstring>
#include "../src/calendar_events.h"

using namespace Calendar;

static const char *SAMPLE =
    R"({"title":"Hebcal Israel December 2026","range":{"start":"2026-12-04","end":"2026-12-10"},)"
    R"("items":[{"title":"24th of Kislev","date":"2026-12-04","category":"hebdate","hebrew":"כ״ד כסלו"},)"
    R"({"title":"25th of Kislev","date":"2026-12-05","category":"hebdate","hebrew":"כ״ה כסלו"},)"
    R"({"title":"Chanukah: 1 Candle","date":"2026-12-04","hdate":"24 Kislev 5787",)"
    R"("category":"holiday","subcat":"major","hebrew":"חנוכה: א׳ נר",)"
    R"("link":"https://hebcal.com/h/chanukah-2026?i=on","memo":"Festival of \"Lights\" {x}"},)"
    R"({"title":"Parashat Vayeshev","date":"2026-12-05","category":"parashat","hebrew":"פרשת וישב",)"
    R"("leyning":{"1":"Genesis 37:1-37:3","torah":"Genesis 37:1-40:23"}},)"
    R"({"title":"Rosh Chodesh Tevet","date":"2026-12-10","category":"roshchodesh",)"
    R"("hebrew":"ראש חודש טבת"},)"
    R"({"title":"Chanukah: 7 Candles","date":"2026-12-10","category":"holiday","subcat":"major",)"
    R"("hebrew":"\u05d7\u05e0\u05d5\u05db\u05d4: \u05d6\u05f3 \u05e0\u05e8\u05d5\u05ea"},)"
    R"({"title":"Yom HaAtzma'ut","date":"2027-05-12","category":"holiday","subcat":"modern",)"
    R"("hebrew":"יום העצמאות","yomtov":false}]})";

int main() {
  Events events = {};
  assert(parseHebcal(SAMPLE, "2026-12-04", events));
  assert(!strcmp(events.fetchedFor, "2026-12-04"));
  char visualDate[HEBREW];
  assert(Hebrew::toVisual("כ״ד כסלו", visualDate, sizeof(visualDate)));
  assert(!strcmp(hebrewDateOn(events, "2026-12-04"), visualDate));
  assert(Hebrew::toVisual("כ״ה כסלו", visualDate, sizeof(visualDate)));
  assert(!strcmp(hebrewDateOn(events, "2026-12-05"), visualDate));
  assert(hebrewDateOn(events, "2026-12-06") == nullptr);
  assert(events.count == 4);  // The parasha is not an event.
  assert(!strcmp(events.items[0].title, "Chanukah: 1 Candle"));
  assert(events.items[0].kind == Kind::Major && events.items[0].icon == Icon::Menorah);
  assert(events.items[0].hebrew[0] != '\0');
  assert(events.items[1].kind == Kind::RoshChodesh && events.items[1].icon == Icon::Crescent);
  assert(events.items[3].kind == Kind::Modern && events.items[3].icon == Icon::IsraelFlag);
  // \u escapes decode to the same text as raw UTF-8.
  char raw[HEBREW];
  assert(Hebrew::toVisual("חנוכה: ז׳ נרות", raw, sizeof(raw)));
  assert(!strcmp(events.items[2].hebrew, raw));

  Events untouched = events;
  assert(!parseHebcal("{\"items\":[{\"title\":", "2026-12-05", untouched));
  assert(!parseHebcal("<html>", "2026-12-05", untouched));
  assert(!parseHebcal("{\"items\":[]}", "2026-12-05", untouched));
  assert(!parseHebcal(R"({"items":[{"date":"2026-12-05","category":"hebdate","hebrew":"invalid"}]})",
                      "2026-12-05", untouched));
  assert(untouched.count == events.count && !strcmp(untouched.fetchedFor, "2026-12-04"));
  assert(hebrewDateOn(untouched, "2026-12-04") != nullptr);

  // A day's events are ordered by kind: the holiday before Rosh Chodesh.
  Event day[2];
  assert(eventsOn(events, "2026-12-10", day, 2) == 2);
  assert(day[0].icon == Icon::Menorah && day[1].icon == Icon::Crescent);
  assert(eventsOn(events, "2026-12-11", day, 2) == 0);

  // Jewish holidays rank before a US holiday on the same day.
  Events christmas = {};
  christmas.count = 1;
  christmas.items[0] = Event{"2024-12-25", "Chanukah: 1 Candle", "", Kind::Major, Icon::Menorah};
  assert(eventsOn(christmas, "2024-12-25", day, 2) == 2);
  assert(day[0].icon == Icon::Menorah && !strcmp(day[1].title, "Christmas"));
  assert(eventsOn(christmas, "2024-12-25", day, 1) == 1 && day[0].icon == Icon::Menorah);

  // US federal holidays in 2026 (calendar dates) and observances.
  struct Expect {
    const char *date, *title;
  };
  const Expect us[] = {
      {"2026-01-01", "New Year's Day"},  {"2026-01-19", "Martin Luther King Jr. Day"},
      {"2026-02-14", "Valentine's Day"}, {"2026-02-16", "Presidents' Day"},
      {"2026-03-17", "St. Patrick's Day"}, {"2026-04-05", "Easter"},
      {"2026-05-10", "Mother's Day"},    {"2026-05-25", "Memorial Day"},
      {"2026-06-19", "Juneteenth"},      {"2026-06-21", "Father's Day"},
      {"2026-07-04", "Independence Day"}, {"2026-09-07", "Labor Day"},
      {"2026-10-12", "Columbus Day"},    {"2026-10-31", "Halloween"},
      {"2026-11-11", "Veterans Day"},    {"2026-11-26", "Thanksgiving"},
      {"2026-12-24", "Christmas Eve"},   {"2026-12-25", "Christmas"},
      {"2026-12-31", "New Year's Eve"},  {"2027-03-28", "Easter"},
      {"2024-05-27", "Memorial Day"},    {"2025-04-20", "Easter"},
  };
  Event holiday;
  for (const Expect &e : us) {
    assert(usHoliday(e.date, holiday));
    assert(!strcmp(holiday.title, e.title));
    assert(!strncmp(holiday.date, e.date, 10));
  }
  assert(usHoliday("2026-11-26", holiday) && holiday.kind == Kind::UsFederal &&
         holiday.icon == Icon::Turkey);
  assert(usHoliday("2026-10-31", holiday) && holiday.kind == Kind::UsObservance);
  assert(!usHoliday("2026-07-03", holiday));
  assert(!usHoliday("2026-11-19", holiday));
  assert(!usHoliday("bad", holiday));
  // June 19, 2033 is a Sunday and also Father's Day: the federal holiday wins.
  assert(usHoliday("2033-06-19", holiday) && !strcmp(holiday.title, "Juneteenth"));

  // Truncation never splits a UTF-8 character; surrogate escapes are dropped.
  char cut[4];
  assert(detail::readString("\"ab\xd7\x90\"", cut, sizeof(cut)) && !strcmp(cut, "ab"));
  assert(detail::readString("\"ab\\u05d0\"", cut, sizeof(cut)) && !strcmp(cut, "ab"));
  assert(detail::readString("\"a\\u05d0\"", cut, sizeof(cut)) && !strcmp(cut, "a\xd7\x90"));
  assert(detail::readString("\"a\\ud83d\\ude00b\"", cut, sizeof(cut)) && !strcmp(cut, "ab"));

  assert(jewishIcon("Rosh Hashana 5787") == Icon::Apple);
  assert(jewishIcon("Rosh Hashana LaBehemot") == Icon::Star);
  assert(jewishIcon("Erev Yom Kippur") == Icon::Dove);
  assert(jewishIcon("Sukkot III (CH''M)") == Icon::Hut);
  assert(jewishIcon("Pesach Sheni") == Icon::Matzah);
  assert(jewishIcon("Yom HaZikaron") == Icon::Candle);
  assert(jewishIcon("Tzom Gedaliah") == Icon::Candle);
  assert(jewishIcon("Herzl Day") == Icon::Star);

  char end[DATE];
  assert(addDays("2026-12-28", 6, end, sizeof(end)) && !strcmp(end, "2027-01-03"));
  assert(addDays("2028-02-25", 6, end, sizeof(end)) && !strcmp(end, "2028-03-02"));
  assert(addDays("2027-02-25", 6, end, sizeof(end)) && !strcmp(end, "2027-03-03"));
  assert(addDays("2026-12-25T22:30", 0, end, sizeof(end)) && !strcmp(end, "2026-12-25"));
  assert(!addDays("2026-02-30", 1, end, sizeof(end)));
  assert(!addDays("garbage", 1, end, sizeof(end)));

  assert(!strcmp(notableDate("2027-03-14"), "Pi Day"));
  assert(!strcmp(notableDate("2028-02-29"), "Leap Day"));
  assert(!strcmp(notableDate("2026-10-13"), "Ada Lovelace Day"));  // 2nd Tuesday
  assert(!notableDate("2026-10-06"));
  assert(!strcmp(notableDate("2027-09-13"), "Programmers' Day"));
  assert(!strcmp(notableDate("2028-09-12"), "Programmers' Day"));  // leap year
  assert(!notableDate("2028-09-13"));
  assert(!notableDate("2026-12-26"));
  assert(!notableDate("garbage"));
  // Solstices in Israel time move between days.
  assert(solsticeDay(2024, true) == 20);   // 20:51 UTC = 23:51 IDT
  assert(solsticeDay(2026, true) == 21);   // 08:24 UTC
  assert(solsticeDay(2026, false) == 21);  // 20:50 UTC = 22:50 IST
  assert(solsticeDay(2027, false) == 22);  // 01:42 UTC
  assert(solsticeDay(2020, false) == 21);  // 10:02 UTC
  assert(!strcmp(notableDate("2024-06-20"), "Longest day of the year"));
  assert(!notableDate("2024-06-21"));
  assert(!strcmp(notableDate("2027-12-22"), "Shortest day of the year"));
  assert(!notableDate("2027-12-21"));
  return 0;
}
