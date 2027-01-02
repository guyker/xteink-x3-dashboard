import json
from datetime import date
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import then_here_digest as digest


class ThenHereTest(unittest.TestCase):
    def setUp(self):
        self.entries = json.loads((digest.ROOT / "then_here_calendar.json").read_text(encoding="utf-8"))
        self.editions, self.ads = digest.load_calendar(self.entries, digest.ROOT)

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
        self.assertNotIn("ad", january)

    def test_gaps_and_dst(self):
        self.assertEqual(digest.build(self.editions, date(2028, 2, 29), 1)["edition"], 0)
        result = digest.build(self.editions, date(2027, 3, 26), 1)
        self.assertEqual(result["until"] - result["from"], 23 * 3600)

    def test_ad_requires_provenance_and_exact_size(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            bitmap = bytes(digest.AD_BYTES)
            (root / "fixture.bin").write_bytes(bitmap)
            entry = {**self.entries[0], "ad": {"file": "fixture.bin", "page": 3, "rights": "test fixture"}}
            editions, assets = digest.load_calendar([entry], root)
            identity = digest.ad_id(bitmap)
            self.assertEqual(editions[0][1]["ad"], identity)
            self.assertEqual(assets[identity], bitmap)
            entry["ad"]["rights"] = ""
            with self.assertRaises(ValueError):
                digest.load_calendar([entry], root)


if __name__ == "__main__":
    unittest.main()
