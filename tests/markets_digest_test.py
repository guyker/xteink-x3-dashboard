import json
from datetime import datetime
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import markets_digest as digest

TZ = digest.TZ


def at(text):
    return datetime.fromisoformat(text).replace(tzinfo=TZ)


def stamp(text):
    return int(at(text).timestamp())


def sources(ten=5.07, gold=3529.0, day="2026-12-30"):
    return {
        "treasury": [["2026-12-24", 4.84, 4.98], ["2026-12-28", 4.85, 5.04],
                     ["2026-12-29", 4.85, ten]],
        "usd_ils": [["2026-12-28", 3.327], ["2026-12-29", 3.321]],
        "boi_rate": [["2026-12-30", 3.25]],
        "brent": [["2026-12-21", 92.01], ["2026-12-22", 93.05]],
        "gold": [day, gold],
        "effr": {"date": "2026-12-28", "rate": 4.14, "low": 4.0, "high": 4.25},
    }


def reply(head="U.S. 10-year up to 5.07%", **overrides):
    data = {"tone": "RATES UP", "head": head, "bullets": [
        {"cat": "rates", "text": "10-year 5.07%, +3 bp on Dec 29; 2-year 4.85%."},
        {"cat": "shekel", "text": "USD/ILS fixing 3.321 on Dec 29."},
        {"cat": "energy", "text": "Brent $93.05 as of Dec 22."},
        {"cat": "next", "text": "Watch: Bank of Israel rate decision, Mon Jan 4."}]}
    data.update(overrides)
    return "```json\n" + json.dumps(data) + "\n```"


class MarketsDigestTest(unittest.TestCase):
    def test_brief_windows_and_next_brief(self):
        cases = {  # Israel time -> (edition, next brief label)
            "2026-12-30T07:52": (0, "16:52"),      # Wednesday morning
            "2026-12-30T16:52": (1, "21:52"),
            "2026-12-30T21:52": (2, "Thu 07:52"),
            "2027-01-01T21:52": (2, "Sat 21:52"),  # Friday evening
            "2027-01-02T10:00": (None, "21:52"),
            "2027-01-02T21:52": (3, "Sun 07:52"),  # Saturday: week ahead
            "2027-01-03T16:52": (None, "Mon 07:52"),
            "2026-12-31T03:00": (None, "07:52"),
        }
        for text, (edition, label) in cases.items():
            with self.subTest(text):
                self.assertEqual(digest.edition_at(at(text)), edition)
                self.assertEqual(digest.next_brief(at(text)), label)
        self.assertEqual(digest.latest_edition(at("2027-01-03T03:00")), 3)

    def test_validate_accepts_only_fact_numbers_and_plain_text(self):
        facts = digest.make_facts(digest.merge(sources(), {}), None, at("2026-12-30T07:52"), 0)
        text = digest.validate(reply(), facts)
        self.assertEqual(text["tone"], "RATES UP")
        self.assertEqual(text["bullets"][1], ["shekel", "USD/ILS fixing 3.321 on Dec 29."])
        bad = {"invented number": reply(head="10-year up 0.6% this week"),
               "advice": reply(head="Investors should buy bonds"),
               "tone": reply(tone="PANIC"),
               "three bullets": reply(bullets=[{"cat": "rates", "text": "Flat."}] * 3),
               "emoji": reply(head="Rates up \U0001F4C8"),
               "too long": reply(head="x" * 64),
               "no JSON": "Sorry, I can't help with that."}
        for name, text in bad.items():
            with self.subTest(name), self.assertRaises(ValueError):
                digest.validate(text, facts)

    def test_ai_writes_once_per_window_and_auto_fills_in(self):
        prompts = []

        def ai(text):
            prompts.append(text)
            return reply()

        first, state = digest.run(stamp("2026-12-30T07:52"), {}, sources(), ai, "{facts}")
        self.assertEqual(len(prompts), 1)
        self.assertIn('"value": "5.07%"', prompts[0])
        result = json.loads(first)
        self.assertEqual((result["edition"], result["ai"], result["next"]), (0, 1, "16:52"))
        self.assertEqual(result["b3_cat"], digest.CATEGORIES.index("next"))
        # Later in the window: no new call; the text stays and the tiles update.
        later, state = digest.run(stamp("2026-12-30T08:52"), state,
                                  sources(gold=3600.0), ai, "{facts}")
        self.assertEqual(len(prompts), 1)
        self.assertEqual(json.loads(later)["head"], result["head"])
        self.assertEqual(json.loads(later)["t4_val"], "$3,600")
        # A rejected reply in the next window falls back to AUTO text and
        # reports the change since the previous brief.
        afternoon, state = digest.run(stamp("2026-12-30T16:52"), state,
                                      sources(ten=5.10), lambda _: reply(head="Up 9%"), "")
        result = json.loads(afternoon)
        self.assertEqual((result["edition"], result["ai"], result["tone"]), (1, 0, ""))
        self.assertTrue(result["b0"].startswith("10-year 5.10% (+6 bp"))
        facts = digest.make_facts(state["series"], state["brief"]["previous"],
                                  at("2026-12-30T17:52"), 1)
        self.assertEqual(facts["items"]["us_10y"]["since_last_brief"], "+3 bp")

    def test_failed_sources_keep_previous_series_and_tiles_mark_old_data(self):
        _, state = digest.run(stamp("2026-12-30T07:52"), {}, sources(), None)
        failed = {name: None for name in sources()}
        failed["gold"] = ["2026-12-31", 3550.0]
        text, state = digest.run(stamp("2026-12-31T07:52"), state, failed, None)
        result = json.loads(text)
        self.assertEqual(result["t0_val"], "5.07%")
        self.assertEqual((result["t3_note"], result["t3_old"]), ("Dec 22  OLD", 1))
        self.assertEqual((result["t4_note"], result["t4_spark"]), ("+0.6%  Dec 31", "0099"))
        self.assertLessEqual(len(text.encode()), digest.MAX_DIGEST_BYTES)
        with self.assertRaises(ValueError):
            digest.run(stamp("2026-12-31T07:52"), {}, failed | {"gold": None}, None)


if __name__ == "__main__":
    unittest.main()
