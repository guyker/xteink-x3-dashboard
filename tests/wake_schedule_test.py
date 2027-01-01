import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import wake_schedule  # noqa: E402


ROOT = Path(__file__).resolve().parents[1]


def config():
    return json.loads((ROOT / "wake_schedule.json").read_text(encoding="utf-8"))


class WakeScheduleTest(unittest.TestCase):
    def check(self, changes):
        value = config()
        changes(value)
        return wake_schedule.parse(value)

    def rejects(self, changes, message):
        with self.assertRaisesRegex(ValueError, message):
            wake_schedule.summary(self.check(changes))

    def test_defaults_keep_the_existing_wake_count(self):
        wakes, fetches, extra = wake_schedule.estimate(wake_schedule.parse(config()))
        self.assertEqual(wakes, [66] * 7)
        self.assertEqual(fetches["weather"], 66 * 7)
        self.assertEqual(fetches["sport"], 24 * 7)
        self.assertEqual(fetches["tech"], 12 * 7)
        self.assertEqual(fetches["wsl"], 24 * 7)
        self.assertFalse(any(extra.values()))
        header = wake_schedule.generate(wake_schedule.parse(config()))
        self.assertIn("{15, 0, 0}, {60, 0, 0}", header)
        self.assertIn("constexpr Plan PLAN = {ANCHOR_MINUTE, GLOBAL_PERIODS, 2,", header)

    def test_older_schedule_without_wsl_keeps_the_default_interval(self):
        plan = self.check(lambda value: value["dashboards"].pop("wsl"))
        self.assertEqual(plan["feeds"]["wsl"]["minutes"], 60)

    def test_slower_global_period_overrides_every_dashboard(self):
        def quieter(value):
            value["global_periods"].insert(0, {"range": "03:00-08:30", "interval_minutes": 120})
        plan = self.check(quieter)
        wakes, _, _ = wake_schedule.estimate(plan)
        self.assertEqual(wakes, [56] * 7)
        morning = [m for m in range(180, 510) if wake_schedule.slot(plan, "weather", m)]
        self.assertEqual(morning, [242, 362, 482])  # 04:02, 06:02, 08:02.
        self.assertEqual([m for m in range(180, 510) if wake_schedule.slot(plan, "sport", m)],
                         morning)

    def test_weekday_quiet_period_and_active_hours(self):
        def weekend(value):
            value["global_periods"].append(
                {"range": "22:00-08:00", "interval_minutes": 0, "days": ["Sat"]})
            value["dashboards"]["markets"]["active"] = [
                {"range": "07:00-23:00", "days": ["Mon", "Tue", "Wed", "Thu", "Fri"]}]
        plan = self.check(weekend)
        wakes, fetches, _ = wake_schedule.estimate(plan)
        self.assertLess(wakes[0], 66)  # Sunday morning is quiet.
        self.assertLess(wakes[6], 66)  # Saturday night too.
        self.assertEqual(wakes[1:6], [66] * 5)
        self.assertEqual(fetches["markets"], 5 * 8)  # 08:02 to 22:02, two-hourly.
        lines, _ = wake_schedule.summary(plan)
        self.assertIn("Sun ", lines[0])

    def test_faster_dashboard_warns_about_extra_wakes(self):
        def fast(value):
            value["dashboards"]["weather"]["interval_minutes"] = 30
            value["dashboards"]["tech"]["interval_minutes"] = 20
        _, warnings = wake_schedule.summary(self.check(fast))
        self.assertTrue(any(text.startswith("tech adds") for text in warnings))

    def test_invalid_settings_are_rejected(self):
        self.rejects(lambda v: v["dashboards"]["weather"].update(interval_minutes=0), "5 to 1440")
        self.rejects(lambda v: v["global_periods"].append(
            {"range": "00:00-24:00", "interval_minutes": 0}), "weather never refreshes")
        self.rejects(lambda v: v["global_periods"].append(
            {"range": "10:00-10:00", "interval_minutes": 60}), "empty")
        self.rejects(lambda v: v["global_periods"].append(
            {"range": "10:00-11:00", "interval_minutes": 60, "days": ["Funday"]}), "unknown day")
        self.rejects(lambda v: v.update(update_minutes=[2]), "update_minutes \\(now dashboards")
        self.rejects(lambda v: v["dashboards"].pop("surf"), "missing surf")
        with self.assertRaisesRegex(ValueError, "duplicate key"):
            json.loads('{"a": 1, "a": 2}', object_pairs_hook=wake_schedule.unique_object)

    def test_comment_keys_are_ignored(self):
        plan = self.check(lambda v: v["dashboards"]["sport"].update(_note="ATP publishes hourly"))
        self.assertEqual(plan["feeds"]["sport"]["minutes"], 60)


if __name__ == "__main__":
    unittest.main()
