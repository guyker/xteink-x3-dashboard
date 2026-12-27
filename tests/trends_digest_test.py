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
    return ('<rss xmlns:ht="https://trends.google.com/trending/rss"><channel>' + "".join(
        "<item><title>{}</title><ht:approx_traffic>{}</ht:approx_traffic></item>".format(
            title, count
        ) for title, count in items
    ) + "</channel></rss>").encode()


class Google(unittest.TestCase):
    def test_selects_two_highest_traffic_supported_titles(self):
        self.assertEqual(t.google_searches(rss([
            ("العربية", "5000+"),
            ("small", "500+"),
            ("בנק ישראל", "2000+"),
            ("big English", "10,000+"),
        ])), [(10000, "big English"), (2000, "בנק ישראל")])

    def test_pads_missing_entries_and_skips_duplicates(self):
        self.assertEqual(t.google_searches(rss([("ไทย", "500+")])), [(0, ""), (0, "")])
        self.assertEqual(t.google_searches(rss([("same", "500+"), ("same", "200+")])),
                         [(500, "same"), (0, "")])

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
        result = t.build(rss([("US query", "2000+"), ("US second", "500+")]),
                         rss([("בנק ישראל", "500+")]),
                         {"trends": []}, generated=123)
        self.assertEqual(result["v"], 1)
        self.assertEqual(result["generated"], 123)
        self.assertEqual(result["il"], "בנק ישראל")
        self.assertEqual((result["us2"], result["us2_traffic"]), ("US second", 500))
        self.assertEqual((result["il2"], result["il2_traffic"]), ("", 0))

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


if __name__ == "__main__":
    unittest.main()
