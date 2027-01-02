import json
from datetime import datetime
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from zoneinfo import ZoneInfo

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import wsl_digest


class CalendarTest(unittest.TestCase):
    def setUp(self):
        self.calendar = json.loads(wsl_digest.CALENDAR.read_text(encoding="utf-8"))

    def test_venue_dates_include_final_day_and_dst_change(self):
        report = wsl_digest.build(self.calendar, 1798819200)
        zone = ZoneInfo("Australia/Melbourne")
        opening = datetime.fromtimestamp(report["s1a"], zone)
        closing = datetime.fromtimestamp(report["s1b"], zone)
        self.assertEqual(opening.isoformat(), "2027-03-25T00:00:00+11:00")
        self.assertEqual(closing.isoformat(), "2027-04-05T00:00:00+10:00")
        self.assertEqual(report["s1t"], (closing.date() - wsl_digest.EPOCH).days)
        self.assertNotIn("s2t", report)
        self.assertEqual((report["count"], report["counted"], report["finale"]), (13, 10, 15000))
        self.assertEqual(report["s13"], "Pipeline")
        self.assertLess(len(json.dumps(report, separators=(",", ":"))), wsl_digest.MAX_DIGEST_BYTES)

    def test_rejects_overlaps_and_text_the_display_cannot_draw(self):
        self.calendar["stops"][1]["start"] = "2027-04-04"
        with self.assertRaisesRegex(ValueError, "cannot overlap"):
            wsl_digest.build(self.calendar, 1)
        self.calendar["stops"][0]["name"] = "Bèlls"
        with self.assertRaisesRegex(ValueError, "ASCII"):
            wsl_digest.build(self.calendar, 1)

    def test_break_types_are_optional_and_bounded(self):
        self.calendar["stops"][0].pop("break")
        report = wsl_digest.build(self.calendar, 1)
        self.assertNotIn("s1k", report)
        self.assertEqual(tuple(report[f"s{i}k"] for i in (2, 3, 6, 12)), (1, 2, 3, 4))
        self.calendar["stops"][0]["break"] = "unknown"
        with self.assertRaisesRegex(ValueError, r"s1\.break"):
            wsl_digest.build(self.calendar, 1)

    def test_guide_follows_the_next_unfinished_stop_and_alerts_need_sources(self):
        report = wsl_digest.build(self.calendar, 1798819200)
        self.assertEqual((report["g"], report["gw"], report["countries"]), (1, "Right-hand point", 10))
        after_bells = report["s1b"]
        report = wsl_digest.build(self.calendar, after_bells)
        self.assertEqual((report["g"], report["s2"]), (2, "Margaret River"))
        self.assertNotIn("ax", report)
        report = wsl_digest.build(self.calendar, report["s13b"])
        self.assertFalse({"g", "gw", "gn"} & report.keys())

        alert = {"title": "Dates changed", "text": "Window moved a week later.",
                 "expires": "2027-03-01T00:00:00+00:00", "source": "https://example.com/news"}
        later = dict(alert, title="Later alert", expires="2027-05-01T00:00:00+00:00")
        self.calendar["alerts"] = [alert, later]
        report = wsl_digest.build(self.calendar, 1798819200)
        self.assertEqual((report["at"], report["ax"]), ("Dates changed", 1803859200))
        report = wsl_digest.build(self.calendar, 1803859200)
        self.assertEqual(report["at"], "Later alert")
        self.calendar["alerts"] = [dict(alert, source="http://example.com/news")]
        with self.assertRaisesRegex(ValueError, "source"):
            wsl_digest.build(self.calendar, 1)
        self.calendar["alerts"] = [dict(alert, expires="2027-03-01T00:00:00")]
        with self.assertRaisesRegex(ValueError, "UTC offset"):
            wsl_digest.build(self.calendar, 1)

    def test_invalid_calendar_keeps_previous_digest(self):
        with TemporaryDirectory() as directory:
            output = Path(directory) / "wsl.json"
            output.write_text("previous", encoding="utf-8")
            invalid = Path(directory) / "calendar.json"
            invalid.write_text("{}", encoding="utf-8")
            args = [sys.executable, str(wsl_digest.CALENDAR.with_name("wsl_digest.py")),
                    "--calendar", str(invalid), "--output", str(output)]
            result = subprocess.run(args, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("WSL calendar not published", result.stderr)
            self.assertEqual(output.read_text(encoding="utf-8"), "previous")


if __name__ == "__main__":
    unittest.main()
