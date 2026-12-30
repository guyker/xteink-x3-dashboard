import json
from datetime import datetime
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import tech_digest as digest

TZ = digest.TZ
CONFIG = digest.load_config()


def stamp(text):
    return int(datetime.fromisoformat(text).replace(tzinfo=TZ).timestamp())


HEADLINES = [
    {"src": "techmeme", "title": "NRG signs a 15-year deal to supply ~1GW of power to an AI "
                                 "hyperscaler", "hours_ago": 2},
    {"src": "techmeme", "title": "Snap settles a child safety lawsuit for up to $500M",
     "hours_ago": 3},
    {"src": "techmeme", "title": "Sources: Intel discussed investing in CPU startup RosaicLabs",
     "hours_ago": 4},
    {"src": "hn", "title": "SectorC: A C compiler in 512 bytes", "points": 41},
    {"src": "hn", "title": "A 26-year-old glibc bug that gives you root", "points": 1315},
    {"src": "github", "title": "Claude Opus 5.6 and Claude Sonnet 5.6 in GitHub Copilot"},
    {"src": "bbc_world", "title": "California braces for another winter storm", "hours_ago": 1},
]


def story(title, text, icon="code", sig="up", lens="dev", ids=(4,)):
    return {"icon": icon, "lens": lens, "sig": sig, "title": title, "text": text,
            "ids": list(ids)}


def reply(**overrides):
    data = {"mood": "WARM",
            "lead": {"icon": "power", "lens": "money", "title": "AI power rush", "ids": [0, 2],
                     "text": "NRG will supply ~1GW for 15 years to an AI hyperscaler."},
            "stories": [story("glibc root bug", "A 26-year-old bug gives root.", "security", "alert"),
                        story("Intel eyes RosaicLabs", "Talks on a CPU startup stake.", "chip",
                              "flat", "money", ids=(2,))],
            "take": "Power deals now drive the AI trade."}
    data.update(overrides)
    return "```json\n" + json.dumps(data) + "\n```"


class TechDigestTest(unittest.TestCase):
    def facts(self):
        local = datetime.fromtimestamp(stamp("2026-12-30T07:52"), TZ)
        return digest.make_facts(HEADLINES, local, "Morning", CONFIG)

    def test_watch_list_flags_whole_words(self):
        facts = self.facts()
        self.assertEqual(facts["headlines"][2]["watch"], ["Intel"])
        self.assertEqual(facts["headlines"][5]["watch"], ["Anthropic", "Copilot"])
        self.assertNotIn("watch", facts["headlines"][3])  # "Arm" is not in "SectorC".

    def test_valid_reply_is_kept(self):
        brief = digest.validate(reply(), self.facts())
        self.assertEqual(brief["mood"], "WARM")
        self.assertEqual(brief["stories"][0]["sig"], "alert")
        self.assertEqual(brief["stories"][1]["lens"], "money")
        # Coverage is counted by Python from the headline ids.
        self.assertEqual([brief["lead"]["cover"], brief["stories"][0]["cover"],
                          brief["stories"][1]["cover"]], ["2 reports", "1315 HN pts", ""])
        self.assertEqual(brief["lead"]["sig"], "")

    def test_bad_replies_are_rejected(self):
        facts = self.facts()
        bad = [reply(mood="BOILING"),
               reply(take="Intel is a buy after the 30% drop."),
               reply(take="Watch the 7GW buildout."),  # 7 is not in the headlines
               reply(stories=[story("x", "y")]),
               reply(stories=[story("x", "y"), story("z", "w", lens="sports")]),
               reply(stories=[story("x", "y"), story("z", "w", ids=(99,))]),
               reply(lead={"icon": "rocket", "title": "x", "text": "y"}),
               reply(take="x" * (digest.TAKE_BYTES + 1)),
               "no json"]
        for text in bad:
            with self.assertRaises((ValueError, TypeError)):
                digest.validate(text, facts)

    def test_marks_runs_week_review_and_countdown(self):
        state, ai = {}, (lambda prompt: reply())
        runs = []
        for when in ("2026-12-30T07:52", "2026-12-30T19:52", "2026-12-31T07:52"):
            text, state = digest.run(stamp(when), state, lambda: HEADLINES, CONFIG, ai, "{facts}")
            data = json.loads(text)
            runs.append(data["lead_n"])
        self.assertEqual(runs, [1, 2, 3])  # NEW, DAY 1 (seen this morning), DAY 2
        self.assertEqual(data["lead_w"], 1)  # Intel is on the watch list.
        self.assertEqual(data["lead_p"], stamp("2026-12-31T07:52") - 2 * 3600)  # newest: 2 h
        self.assertEqual((data["ev"], data["ev_d"]), ("CES", 6))
        self.assertNotIn("wk", data)
        text, state = digest.run(stamp("2027-01-02T08:52"), state, lambda: HEADLINES, CONFIG)
        data = json.loads(text)  # Saturday: the same story only once.
        self.assertEqual((data["wk"], data["w0"], data["w0_d"], data["w0_m"]),
                         (1, "AI power rush", "Thu AM", 4))  # its latest brief
        self.assertNotIn("w1", data)

    def test_next_event(self):
        events = CONFIG["events"]
        at = lambda day: datetime.fromisoformat(day).replace(tzinfo=TZ)
        self.assertEqual(digest.next_event(at("2027-01-07T10:00"), events), ("CES", 0))
        self.assertIsNone(digest.next_event(at("2027-01-10T10:00"), events))  # MWC > 21 days
        self.assertEqual(digest.next_event(at("2027-02-10T10:00"), events), ("MWC", 19))

    def test_auto_brief_puts_watch_list_matches_first(self):
        brief = digest.auto_brief(HEADLINES, CONFIG)
        self.assertTrue(brief["lead"]["text"].startswith("Sources: Intel"))
        self.assertEqual((brief["lead"]["icon"], brief["lead"]["lens"]), ("deal", "money"))
        first, second = brief["stories"]
        self.assertEqual((first["text"], first["lens"]), (HEADLINES[5]["title"], "dev"))  # GitHub
        self.assertEqual((second["text"], second["icon"], second["lens"]),
                         (HEADLINES[6]["title"], "world", "world"))
        no_github = digest.auto_brief(HEADLINES[:5], CONFIG)
        first, second = no_github["stories"]
        self.assertTrue(first["text"].startswith("A 26-year-old glibc"))  # most points
        self.assertEqual(first["icon"], "security")
        self.assertTrue(second["text"].startswith("NRG"))  # no world news: the next tech news

    def test_ai_only_at_the_start_of_a_window(self):
        calls = []

        def ai(text):
            calls.append(text)
            return reply()

        state = {}
        for when, asked in (("2026-12-30T07:52", 1), ("2026-12-30T08:52", 1),
                            ("2026-12-30T19:52", 2), ("2027-01-02T08:52", 2)):  # Saturday
            text, state = digest.run(stamp(when), state, lambda: HEADLINES, CONFIG, ai, "{facts}")
            self.assertEqual(len(calls), asked, when)
        data = json.loads(text)
        self.assertEqual((data["ai"], data["ed"], data["next"]), (1, "Evening", "Sun 07:52"))
        self.assertEqual((data["mh"], state["moods"]), ("44", [4, 4]))  # one per AI brief
        self.assertEqual(data["generated"], stamp("2027-01-02T08:52"))

    def test_rejected_reply_falls_back_to_auto(self):
        text, state = digest.run(stamp("2026-12-30T07:52"), {}, lambda: HEADLINES, CONFIG,
                                 lambda prompt: reply(mood="BOILING"), "{facts}")
        data = json.loads(text)
        self.assertEqual((data["ai"], data["mood"], data["take"], data["lead_t"]), (0, 0, "", ""))
        self.assertEqual(state["brief"]["key"], "2026-12-30-Morning")

    def test_between_windows_headlines_are_not_fetched(self):
        _, state = digest.run(stamp("2026-12-30T07:52"), {}, lambda: HEADLINES, CONFIG)

        def fail():
            raise AssertionError("fetched between windows")

        digest.run(stamp("2026-12-30T10:52"), state, fail, CONFIG)


if __name__ == "__main__":
    unittest.main()
