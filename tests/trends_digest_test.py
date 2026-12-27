"""Host tests for tools/trends_digest.py."""
import io
import json
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from unittest.mock import patch

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
import trends_digest as t  # noqa: E402


def rss(items):
    """items: (title, traffic) or (title, traffic, extra item XML)."""
    return ('<rss xmlns:ht="https://trends.google.com/trending/rss"><channel>' + "".join(
        "<item><title>{}</title><ht:approx_traffic>{}</ht:approx_traffic>{}</item>".format(
            item[0], item[1], item[2] if len(item) > 2 else ""
        ) for item in items
    ) + "</channel></rss>").encode()


def news(headline, source):
    return ("<ht:news_item><ht:news_item_title>{}</ht:news_item_title>"
            "<ht:news_item_source>{}</ht:news_item_source></ht:news_item>").format(headline, source)


class Google(unittest.TestCase):
    def test_selects_three_highest_traffic_supported_titles(self):
        result = t.google_searches(rss([
            ("العربية", "5000+"),
            ("small", "500+"),
            ("בנק ישראל", "2000+"),
            ("big English", "10,000+"),
            ("tiny", "100+"),
        ]))
        self.assertEqual([(s["traffic"], s["title"]) for s in result],
                         [(10000, "big English"), (2000, "בנק ישראל"), (500, "small")])

    def test_pads_missing_entries_and_skips_duplicates(self):
        self.assertEqual([s["title"] for s in t.google_searches(rss([("ไทย", "500+")]))],
                         ["", "", ""])
        result = t.google_searches(rss([("same", "500+"), ("same", "200+")]))
        self.assertEqual([(s["traffic"], s["title"]) for s in result],
                         [(500, "same"), (0, ""), (0, "")])

    def test_start_time_kind_and_first_drawable_headline(self):
        extra = ("<pubDate>Sun, 27 Dec 2026 14:20:00 -0800</pubDate>" +
                 news("خبر", "مصدر") + news("Preview: Wizards play Cavaliers", "Bullets Forever"))
        (search, *_) = t.google_searches(rss([("wizards vs cavaliers", "5000+", extra)]))
        self.assertEqual(search["started"], 1798410000)
        self.assertEqual(search["kind"], "sport")
        self.assertEqual((search["news"], search["source"]),
                         ("Preview: Wizards play Cavaliers", "Bullets Forever"))

    def test_kind_guesses(self):
        self.assertEqual(t.kind_of("weather tomorrow", []), "weather")
        self.assertEqual(t.kind_of("רכבת ישראל", []), "transit")
        self.assertEqual(t.kind_of("idris elba", [("A Netflix series", "USA Today")]), "screen")
        self.assertEqual(t.kind_of("brooklyn", [("A story", "Local news")]), "")
        self.assertEqual(t.kind_of("hawks vs spurs", [("Storm delays tip-off", "ESPN")]), "sport")
    def test_drawable_accepts_mixed_hebrew_and_ascii(self):
        self.assertTrue(t.drawable("כנסת 2026"))
        self.assertFalse(t.drawable("שלום 😀"))


class Bluesky(unittest.TestCase):
    def test_first_trending_eligible_topic_with_description(self):
        data = {"trends": [
            {"displayName": "politics", "description": "x", "category": "politics",
             "status": "trending"},
            {"displayName": "cooling", "description": "x", "category": "culture",
             "status": "cooling"},
            {"displayName": "Science news", "description": "A useful description.",
             "category": "science-tech", "status": "trending"},
        ]}
        self.assertEqual(t.bluesky_topic(data), {
            "topic": "Science news", "description": "A useful description.",
            "category": "science-tech",
        })

    def test_no_match_is_empty_not_out_of_scope_fallback(self):
        data = {"trends": [
            {"displayName": "Cool", "description": "text", "category": "culture",
             "status": "cooling"},
            {"displayName": "Politics", "description": "text", "category": "politics",
             "status": "trending"},
        ]}
        self.assertEqual(t.bluesky_topic(data), {"topic": "", "description": "", "category": ""})


class Digest(unittest.TestCase):
    def test_versioned_json_keeps_hebrew_as_utf8(self):
        result, _ = t.build(rss([("US query", "2000+"), ("US second", "500+")]),
                            rss([("בנק ישראל", "500+")]),
                            {"trends": []}, generated=123)
        self.assertEqual(result["v"], 1)
        self.assertEqual(result["generated"], 123)
        self.assertEqual(result["il"], "בנק ישראל")
        self.assertEqual((result["us2"], result["us2_traffic"]), ("US second", 500))
        self.assertEqual((result["il2"], result["il2_traffic"]), ("", 0))
        self.assertEqual((result["us3"], result["us_news"], result["us_kind"]), ("", "", ""))
        # A first run has no history: no marks or earlier #1s.
        self.assertEqual((result["us_mark"], result["us_earlier"]), ("", ""))
        self.assertEqual((result["us_top_since"], result["us_mix"]), (123, "0,0,0,0"))

    def test_main_writes_utf8_digest_and_ascii_console_output(self):
        google_us = rss([("US query", "2000+")])
        google_il = rss([("בנק ישראל", "500+")])
        responses = {
            t.GOOGLE_US: google_us,
            t.GOOGLE_IL: google_il,
            t.BLUESKY: json.dumps({"trends": []}).encode(),
        }
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "trends.json")
            output = io.StringIO()
            with patch.object(sys, "argv", ["trends_digest.py", "--output", path]), \
                    patch.object(t, "fetch", side_effect=lambda url: responses[url]), \
                    redirect_stdout(output):
                t.main()
            with open(path, encoding="utf-8") as digest:
                self.assertIn("בנק ישראל", digest.read())
            self.assertTrue(output.getvalue().isascii())
            # The history file is written next to the digest and read on the next run.
            with open(os.path.join(directory, "trends-state.json"), encoding="utf-8") as state:
                self.assertEqual(json.load(state)["il"]["ranks"], ["בנק ישראל"])
            responses[t.GOOGLE_US] = rss([("Other query", "5000+"), ("US query", "2000+")])
            with patch.object(sys, "argv", ["trends_digest.py", "--output", path]), \
                    patch.object(t, "fetch", side_effect=lambda url: responses[url]), \
                    redirect_stdout(io.StringIO()):
                t.main()
            with open(path, encoding="utf-8") as digest:
                second = json.load(digest)
            self.assertEqual((second["us_mark"], second["us2_mark"]), ("new", "down"))
            self.assertIn(" US query", second["us_earlier"])


class History(unittest.TestCase):
    NOW = 1798400000

    def searches(self, *titles, kind="sport"):
        return [{"title": title, "kind": kind} for title in titles] + \
               [{"title": "", "kind": ""}] * (3 - len(titles))

    def test_marks_new_up_down_only_with_fresh_ranks(self):
        old = {"ranks": ["a", "b", "c"], "tops": [], "seen": {"d": ["", self.NOW - 3600]}}
        fields, _ = t.advance(self.searches("b", "a", "d"), old, self.NOW, True)
        self.assertEqual(fields["marks"], ["up", "down", ""])
        fields, _ = t.advance(self.searches("x", "a"), old, self.NOW, True)
        self.assertEqual(fields["marks"], ["new", "down", ""])
        fields, _ = t.advance(self.searches("x", "a"), old, self.NOW, False)
        self.assertEqual(fields["marks"], ["", "", ""])

    def test_top_history_keeps_since_and_lists_recent_earlier_tops(self):
        old = {"tops": [[self.NOW - 30 * 3600, "too old"], [self.NOW - 5 * 3600, "one"],
                        [self.NOW - 3600, "two|x"]]}
        fields, state = t.advance(self.searches("two|x"), old, self.NOW, True)
        self.assertEqual(fields["top_since"], self.NOW - 3600)
        self.assertEqual(fields["earlier"], f"{self.NOW - 5 * 3600} one")
        fields, state = t.advance(self.searches("three"), state, self.NOW + 60, True)
        self.assertEqual(fields["top_since"], self.NOW + 60)
        self.assertEqual(fields["earlier"],
                         f"{self.NOW - 5 * 3600} one|{self.NOW - 3600} two/x")
        # The current #1 stays even after 24 hours on top.
        fields, _ = t.advance(self.searches("three"), state, self.NOW + 30 * 3600, True)
        self.assertEqual((fields["top_since"], fields["earlier"]), (self.NOW + 60, ""))

    def test_mix_counts_kinds_seen_in_24_hours(self):
        old = {"seen": {"old": ["weather", self.NOW - 25 * 3600],
                        "show": ["screen", self.NOW - 3600], "bad": "x"}}
        fields, state = t.advance(
            [{"title": "a", "kind": "sport"}, {"title": "b", "kind": "sport"},
             {"title": "c", "kind": "transit"}], old, self.NOW, True)
        self.assertEqual(fields["mix"], "2,1,0,1")
        self.assertNotIn("old", state["seen"])

    def test_both_flags_searches_shared_with_the_other_region(self):
        self.assertTrue(t.related("Lionel Messi transfer", "transfer news for Lionel Messi"))
        self.assertTrue(t.related("Same", "same"))
        self.assertFalse(t.related("apple earnings", "apple pie recipe"))
        self.assertFalse(t.related("weather tomorrow", "kansas city weather"))
        self.assertFalse(t.related("", "messi"))
        digest, _ = t.build(
            rss([("lionel messi transfer", "2000+"), ("apple earnings", "500+")]),
            rss([("apple pie recipe", "500+"), ("lionel messi retirement", "200+")]),
            {"trends": []}, generated=self.NOW)
        self.assertEqual((digest["us_both"], digest["us2_both"]), (1, 0))
        self.assertEqual((digest["il_both"], digest["il2_both"]), (0, 1))

    def test_bad_or_stale_state_is_treated_as_a_first_run(self):
        xml = rss([("a", "500+")])
        stale = {"v": 1, "generated": self.NOW - 4 * 3600,
                 "us": {"ranks": ["b"], "tops": [], "seen": {}}}
        digest, _ = t.build(xml, xml, {"trends": []}, generated=self.NOW, state=stale)
        self.assertEqual(digest["us_mark"], "")
        digest, _ = t.build(xml, xml, {"trends": []}, generated=self.NOW,
                            state={"v": 99, "us": "junk"})
        self.assertEqual(digest["us_mark"], "")


if __name__ == "__main__":
    unittest.main()
