import json
from datetime import date
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from urllib.error import HTTPError

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import then_here_digest as digest

WIKITEXT = """{{לוח ינואר}}
'''2 בינואר''' הוא היום השני בשנה.
== אירועים היסטוריים ביום זה ==
* [[1492]] – השלמת ה[[רקונקיסטה]] עם כיבושה של [[גרנדה (ספרד)|גרנדה]]
* [[1935]] – העלייה לקרקע של קיבוץ [[שער העמקים]]<ref>מקור</ref>
* [[1974]] – הורדת המהירות במהלך ה[[אמברגו]] של [[אופ"ק]]
* [[1981]] – Latin text is skipped
** [[1982]] – שורת משנה
== נולדו ==
* [[1943]] – [[דניאל פאר]], [[עיתונאי]] ושדרן טלוויזיה [[ישראלי]] (נפטר ב-[[2017]])
== נפטרו ==
* [[1927]] – [[אחד העם]], סופר ומנהיג ציוני (נולד ב-[[1856]])
== חגים ==
* [[1990]] – לא אירוע
"""

LAWS = [
    {"Id": 1, "Name": 'חוק הפעלת רכב (מנועים ודלק), התשכ"א-1961', "KnessetNum": 4,
     "PublicationDate": "1961-01-02T00:00:00+02:00", "IsBasicLaw": False, "LawValidityDesc": "תקף"},
    {"Id": 2, "Name": "פקודת העיריות (אספקת מים), 1936", "KnessetNum": None,
     "PublicationDate": "1936-01-02T00:00:00+02:00", "IsBasicLaw": False, "LawValidityDesc": "נושן"},
    {"Id": 3, "Name": 'חוק-יסוד: הממשלה, התשנ"ב-1992', "KnessetNum": 12,
     "PublicationDate": "1992-01-02T00:00:00+02:00", "IsBasicLaw": True, "LawValidityDesc": "בטל"},
    {"Id": 4, "Name": "חוק אחר", "KnessetNum": 5, "PublicationDate": "1962-01-03T00:00:00+02:00",
     "IsBasicLaw": False, "LawValidityDesc": "תקף"},
]


class ThenHereTest(unittest.TestCase):
    def setUp(self):
        self.entries = json.loads((digest.ROOT / "then_here_calendar.json").read_text(encoding="utf-8"))
        self.editions, self.photos = digest.load_calendar(self.entries, digest.ROOT / "then_here_photos")

    def test_weekday_then_latest_and_friday_fallback(self):
        old = next(data for when, data in self.editions if when == date(1949, 1, 7))
        newer = {**old, "edition": 19550107}
        # 1949 and 1955 both had a Friday on Jan 7; a newer Tuesday is not picked.
        added = [(date(1955, 1, 7), newer), (date(1964, 1, 7), {**newer, "edition": 19640107})]
        result = digest.build(self.editions + added, date(2028, 1, 8), 1)
        self.assertEqual((result["edition"], result["fallback"]), (19550107, 1))
        january = digest.build(self.editions, date(2027, 1, 2), 1)
        self.assertEqual(january["edition"], 19520102)
        self.assertGreater(len(january["summary"]), 64)
        self.assertEqual(january["photo"], digest.photo_id(self.photos[january["photo"]]))
        self.assertEqual((january["day"], january["order"]), ("2 בינואר", "np"))

    def test_gaps_and_dst(self):
        empty = digest.build(self.editions, date(2028, 2, 29), 1)
        self.assertEqual((empty["edition"], empty["order"]), (0, ""))
        result = digest.build(self.editions, date(2027, 3, 26), 1)
        self.assertEqual(result["until"] - result["from"], 23 * 3600)

    def test_photo_requires_provenance_and_exact_size(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            bitmap = bytes(digest.PHOTO_BYTES)
            (root / "fixture.bin").write_bytes(bitmap)
            photo = {"file": "fixture.bin", "caption": "תצלום", "credit": "צילום: לע״מ",
                     "source": "https://example.org/", "license": "public domain"}
            entry = {**self.entries[0], "photo": photo}
            editions, assets = digest.load_calendar([entry], root)
            identity = digest.photo_id(bitmap)
            self.assertEqual(editions[0][1]["photo"], identity)
            self.assertEqual(assets[identity], bitmap)
            photo["license"] = ""
            with self.assertRaises(ValueError):
                digest.load_calendar([entry], root)

    def test_wikipedia_cleaning_and_ranking(self):
        items = digest.wiki_items(WIKITEXT)
        self.assertIn((1974, "event", "הורדת המהירות במהלך האמברגו של אופ״ק"), items)
        self.assertIn((1943, "born", "הולדת דניאל פאר, עיתונאי ושדרן טלוויזיה ישראלי"), items)
        self.assertNotIn(1981, [year for year, _, _ in items])  # Latin letters
        self.assertNotIn(1982, [year for year, _, _ in items])  # sub-rows
        self.assertNotIn(1990, [year for year, _, _ in items])  # other sections
        result = digest.wiki_section(WIKITEXT, 7, date(2027, 1, 2))
        # The 100th anniversary of an Israeli-related death outranks older events.
        self.assertEqual((result["w0_y"], result["w0"]), (1927, "פטירת אחד העם, סופר ומנהיג ציוני"))
        # Rows prefer events and are listed by year.
        self.assertEqual([result[f"w{i}_y"] for i in (1, 2, 3)], [1492, 1935, 1974])
        self.assertEqual(result["w_rev"], 7)
        self.assertEqual(digest.shorten("אחת שתיים, שלוש ארבע", 14), "אחת שתיים")
        self.assertEqual(digest.shorten("אחת שתיים שלוש ארבע", 14), "אחת שתיים...")

    def test_laws_and_section_order(self):
        laws = digest.law_section(LAWS, date(2027, 1, 2))
        # A basic law leads; names lose their Hebrew and civil year suffix.
        self.assertEqual((laws["k0"], laws["k0_y"], laws["k0_n"]), ("חוק-יסוד: הממשלה", 1992, 12))
        self.assertEqual([laws["k1_y"], laws["k2_y"]], [1936, 1961])
        self.assertEqual((laws["k1"], laws["k2"]), ("פקודת העיריות (אספקת מים)",
                                                    "חוק הפעלת רכב (מנועים ודלק)"))
        self.assertNotIn("k3", laws)
        wiki = digest.wiki_section(WIKITEXT, 7, date(2027, 1, 2))
        result = digest.build(self.editions, date(2027, 1, 2), 1, wiki, laws)
        # Wikipedia 12 (6 + 4 Israeli + 2), newspaper 9 (75 years), laws 4 (basic law), photo 4.
        self.assertEqual(result["order"], "wnkp")
        self.assertNotIn("w_score", result)
        self.assertNotIn("k_score", result)
        encoded = json.dumps(result, ensure_ascii=False, separators=(",", ":")).encode()
        self.assertLess(len(encoded), digest.MAX_DIGEST_BYTES)

    def test_state_reuses_the_day_and_skips_failures(self):
        calls = []

        def wiki(day):
            calls.append(day)
            return {"w0_y": 1927, "w0": "אירוע"}

        def laws(day):
            raise OSError("offline")

        today = date(2027, 1, 2)
        found, state = digest.sections({}, today, {"wiki": wiki, "laws": laws})
        self.assertEqual((list(found), list(state["sections"])), (["wiki"], ["wiki"]))
        found, _ = digest.sections(state, today, {"wiki": wiki, "laws": laws})
        self.assertEqual((len(calls), list(found)), (1, ["wiki"]))
        digest.sections(state, date(2027, 1, 3), {"wiki": wiki})
        self.assertEqual(len(calls), 2)

    def test_laws_snapshot_publishes_when_live_api_fails_and_is_not_cached_as_live(self):
        today = date(2027, 1, 2)
        snapshot_date = date(2027, 1, 1)
        with TemporaryDirectory() as directory:
            path = Path(directory) / "laws.json"
            path.write_bytes(digest.encode_law_snapshot(LAWS, snapshot_date))
            blocked = HTTPError(digest.LAWS_API, 481, "blocked", None, None)
            with patch.object(digest, "fetch", side_effect=blocked):
                found, state = digest.sections({}, today, {"laws": digest.fetch_laws})
            laws = digest.with_law_snapshot(found, today, path)
            self.assertEqual((laws["k0_y"], laws["k0_n"]), (1992, 12))
            self.assertEqual(laws["k_snapshot"], snapshot_date.isoformat())
            self.assertNotIn("laws", state["sections"])
            self.assertIn("k", digest.build(self.editions, today, 1, laws=laws)["order"])
            self.assertFalse(digest.with_law_snapshot({}, date(2027, 1, 4), path))
            self.assertEqual(digest.with_law_snapshot({"laws": {}}, today, path), {})


if __name__ == "__main__":
    unittest.main()
