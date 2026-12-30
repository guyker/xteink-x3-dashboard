import json
from datetime import datetime
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import markets_digest as digest

TZ = digest.TZ
CONFIG = digest.load_config()


def at(text):
    return datetime.fromisoformat(text).replace(tzinfo=TZ)


def stamp(text):
    return int(at(text).timestamp())


def config(**overrides):
    return dict(CONFIG, **overrides)


def sources(ten=5.07, gold=3529.0, day="2026-12-30"):
    return {
        "us_2y": [["2026-12-24", 4.84], ["2026-12-28", 4.85], ["2026-12-29", 4.85]],
        "us_10y": [["2026-12-24", 4.98], ["2026-12-28", 5.04], ["2026-12-29", ten]],
        "spread": [["2026-12-24", 14], ["2026-12-28", 19], ["2026-12-29", round((ten - 4.85) * 100)]],
        "usd_ils": [["2026-12-28", 3.327], ["2026-12-29", 3.321]],
        "boi_rate": [["2026-12-30", 3.25]],
        "fed_range": [["2026-12-28", 4.0, 4.25]],
        "brent": [["2026-12-21", 92.01], ["2026-12-22", 93.05]],
        "gold": [[day, gold]],
        "bitcoin": [["2026-12-29", 48938.6], ["2026-12-30", 48645.5]],
        "cpi": [["2026-10-01", 3.1], ["2026-11-01", 3.3]],
    }


def reply(head="U.S. 10-year up to 5.07%", tiles=("bitcoin", "cpi", "brent"), **overrides):
    data = {"tone": "RATES UP", "head": head, "tiles": list(tiles), "bullets": [
        {"cat": "rates", "text": "10-year 5.07%, +3 bp on Dec 29; 2-year 4.85%."},
        {"cat": "shekel", "text": "USD/ILS fixing 3.321 on Dec 29."},
        {"cat": "crypto", "text": "Bitcoin $48,646, -0.6% since Dec 29."},
        {"cat": "next", "text": "Watch: Bank of Israel rate decision, Mon Jan 4."}]}
    data.update(overrides)
    return "```json\n" + json.dumps(data) + "\n```"


def facts(when="2026-12-30T07:52"):
    return digest.make_facts(digest.merge(sources(), {}), None, at(when), 0)


class MarketsDigestTest(unittest.TestCase):
    def test_brief_windows_and_next_brief(self):
        schedule = CONFIG["schedule"]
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
                self.assertEqual(digest.edition_at(at(text), schedule), edition)
                self.assertEqual(digest.next_brief(at(text), schedule), label)
        self.assertEqual(digest.latest_edition(at("2027-01-03T03:00"), schedule), 3)
        noon = [{"edition": "Morning", "days": ["Wed"], "from": 12, "to": 13}]
        self.assertEqual(digest.next_brief(at("2026-12-30T07:52"), noon), "12:52")
        self.assertEqual(digest.next_brief(at("2026-12-30T12:52"), noon), "Wed 12:52")

    def test_config_rejects_unknown_tiles_and_windows(self):
        for bad in ({"always": ["nasdaq"]}, {"groups": ["tech"]},
                    {"always": list(digest.ITEMS)[:6]},
                    {"schedule": [{"edition": "Noon", "days": ["Mon"], "from": 1, "to": 2}]}):
            with self.subTest(bad), tempfile.TemporaryDirectory() as folder:
                path = Path(folder) / "config.json"
                path.write_text(json.dumps(bad))
                with self.assertRaises(ValueError):
                    digest.load_config(path)

    def test_validate_accepts_only_fact_numbers_and_listed_tiles(self):
        text = digest.validate(reply(), facts(), CONFIG)
        self.assertEqual(text["tone"], "RATES UP")
        self.assertEqual(text["picked"], ["bitcoin", "cpi", "brent"])
        for tiles in (("us_10y", "cpi", "brent"), ("cpi", "cpi", "brent"), ("cpi",),
                      ("nasdaq", "cpi", "brent")):
            with self.subTest(tiles):
                self.assertIsNone(digest.validate(reply(tiles=tiles), facts(), CONFIG)["picked"])
        bad = {"invented number": reply(head="10-year up 0.8% this week"),
               "advice": reply(head="Investors should buy bonds"),
               "tone": reply(tone="PANIC"),
               "three bullets": reply(bullets=[{"cat": "rates", "text": "Flat."}] * 3),
               "emoji": reply(head="Rates up \U0001F4C8"),
               "too long": reply(head="x" * 64),
               "no JSON": "Sorry, I can't help with that."}
        for name, text in bad.items():
            with self.subTest(name), self.assertRaises(ValueError):
                digest.validate(text, facts(), CONFIG)

    def test_ai_picks_tiles_after_the_always_ones_once_per_window(self):
        prompts = []

        def ai(text):
            prompts.append(text)
            return reply()

        first, state = digest.run(stamp("2026-12-30T07:52"), {}, sources(), CONFIG, ai,
                                  "{tile_count} of {choices}; fixed {always}; {facts}")
        self.assertEqual(len(prompts), 1)
        self.assertTrue(prompts[0].startswith("3 of "))
        self.assertIn("fixed us_10y, usd_ils", prompts[0])
        result = json.loads(first)
        self.assertEqual((result["edition"], result["ai"], result["next"]), (0, 1, "16:52"))
        labels = [result[f"t{i}_label"] for i in range(5)]
        self.assertEqual(labels, ["US 10Y", "USD/ILS", "BITCOIN", "CPI Y/Y", "BRENT"])
        self.assertEqual([result.get(f"t{i}_ai", 0) for i in range(5)], [0, 0, 1, 1, 1])
        self.assertEqual((result["t3_val"], result["t3_note"]), ("3.3%", "+0.2 pt  Nov"))
        # Later in the window: no new call; the pick stays and values update.
        later, state = digest.run(stamp("2026-12-30T08:52"), state, sources(ten=5.10),
                                  CONFIG, ai, "")
        self.assertEqual(len(prompts), 1)
        self.assertEqual(json.loads(later)["t2_label"], "BITCOIN")
        self.assertEqual(json.loads(later)["t0_val"], "5.10%")
        # A rejected reply in the next window: AUTO text and the auto tiles.
        afternoon, state = digest.run(stamp("2026-12-30T16:52"), state, sources(ten=5.10),
                                      CONFIG, lambda _: reply(head="Up 9%"), "")
        result = json.loads(afternoon)
        self.assertEqual((result["edition"], result["ai"], result["tone"]), (1, 0, ""))
        self.assertEqual([result[f"t{i}_label"] for i in range(5)],
                         ["US 10Y", "USD/ILS", "10Y-2Y", "BRENT", "GOLD"])
        self.assertNotIn("t2_ai", result)
        self.assertTrue(result["b0"].startswith("10-year 5.10% (+6 bp"))
        later = digest.make_facts(state["series"], state["brief"]["previous"],
                                  at("2026-12-30T17:52"), 1)
        self.assertEqual(later["items"]["us_10y"]["since_last_brief"], "+3 bp")

    def test_without_always_tiles_ai_picks_all_five(self):
        no_pins = config(always=[])
        text = digest.validate(reply(tiles=("us_10y", "usd_ils", "bitcoin", "cpi", "brent")),
                               facts(), no_pins)
        self.assertEqual(len(text["picked"]), 5)
        result = json.loads(digest.run(stamp("2026-12-30T07:52"), {}, sources(), no_pins,
                                       lambda _: reply(tiles=("gold", "cpi", "brent",
                                                              "bitcoin", "spread")), "")[0])
        self.assertEqual(result["t0_label"], "GOLD")
        self.assertEqual(sum(result.get(f"t{i}_ai", 0) for i in range(5)), 5)

    def test_failed_sources_keep_previous_series_and_tiles_mark_old_data(self):
        _, state = digest.run(stamp("2026-12-30T07:52"), {}, sources(), CONFIG)
        failed = {"gold": [["2026-12-31", 3550.0]]}
        text, state = digest.run(stamp("2026-12-31T07:52"), state, failed, CONFIG)
        result = json.loads(text)
        self.assertEqual(result["t0_val"], "5.07%")
        self.assertEqual((result["t3_note"], result["t3_old"]), ("Dec 22  OLD", 1))
        self.assertEqual((result["t4_note"], result["t4_spark"]), ("+0.6%  Dec 31", "0099"))
        self.assertLessEqual(len(text.encode()), digest.MAX_DIGEST_BYTES)
        with self.assertRaises(ValueError):
            digest.run(stamp("2026-12-31T07:52"), {}, {}, CONFIG)

    def test_source_parsers(self):
        csv = "observation_date,CPIAUCSL\n" + "".join(
            f"2025-{m:02d}-01,{100 + m}\n" for m in range(1, 13)) + "2026-01-01,.\n2026-02-01,115.6\n"
        self.assertEqual(digest.fred_rows(csv, "fred_yoy"), [["2026-02-01", 13.3]])
        self.assertEqual(digest.fred_rows(csv, "fred_diff")[-1], ["2025-12-01", 1])
        daily = json.dumps({"data": [{"asset": "btc", "time": "2026-12-29T00:00:00.000Z",
                                      "ReferenceRateUSD": "48938.6"}]})
        hourly = json.dumps({"data": [{"asset": "btc", "time": "2026-12-30T13:00:00.000Z",
                                       "ReferenceRateUSD": "48645.50"}]})
        self.assertEqual(digest.coin_rows(daily, hourly, ["btc"]),
                         {"btc": [["2026-12-29", 48938.6], ["2026-12-30", 48645.5]]})


if __name__ == "__main__":
    unittest.main()
