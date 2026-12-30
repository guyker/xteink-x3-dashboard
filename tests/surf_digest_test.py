"""Host tests for tools/surf_digest.py rules: python tests/surf_digest_test.py"""
import os
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
import surf_digest as s  # noqa: E402


def conditions(**changes):
    base = {"storm": None, "rip": None, "gust": 10, "rain48": 0, "dust": 5, "uv": 3,
            "daylight": True, "wave": 0.5, "month": 11, "hour": 12}
    base.update(changes)
    return base


class FixedSlots(unittest.TestCase):
    def test_surface(self):
        self.assertEqual(s.surface(5, 0.6, 0.02)[0], "surface.clean")
        self.assertEqual(s.surface(12, 0.6, 0.02)[0], "surface.textured")
        self.assertEqual(s.surface(5, 0.6, 0.4)[0], "surface.choppy")
        self.assertEqual(s.surface(25, 0.6, 0.0)[0], "surface.choppy")

    def test_wind_relation_at_west_facing_beach(self):
        self.assertEqual(s.wind_relation(90, 270), "offshore")
        self.assertEqual(s.wind_relation(260, 270), "onshore")
        self.assertEqual(s.wind_relation(0, 270), "cross")
        self.assertEqual(s.wind_relation(315, 270), "onshore")
        self.assertEqual(s.wind_relation(316, 270), "cross")

    def test_wetsuit(self):
        self.assertEqual([s.wetsuit(t) for t in (28, 24, 20, 19, 17)],
                         ["no suit", "no suit", "3/2", "3/2", "4/3"])


class CloudCover(unittest.TestCase):
    def test_dominant_cloud_layer(self):
        self.assertEqual(s.cloud_layer(30, 20, 5), 1)
        self.assertEqual(s.cloud_layer(20, 40, 12), 2)
        self.assertEqual(s.cloud_layer(5, 10, 80), 3)
        self.assertEqual(s.cloud_layer(74, 82, 0), 4)
        self.assertIsNone(s.cloud_layer(7, 6, 10))
        self.assertIsNone(s.cloud_layer(60, None, 0))

    def test_digest_aligns_cloud_cover_to_wave_hours(self):
        start = 1798304400
        times = [start + i * 3600 for i in range(s.HOURS)]
        marine = {"hourly": {"time": times, "wave_height": [0.5] * s.HOURS}}
        marine["hourly"]["swell_wave_direction"] = [270, None, 310]
        marine["hourly"]["swell_wave_height"] = [0.32, None, 0.41]
        weather = {"hourly": {"time": [start - 3600, *times[:3]],
                              "wind_direction_10m": [270, 90, 90, 90],
                              "cloud_cover": [90, 0, None, 100],
                              "cloud_cover_low": [90, 0, 12, 20],
                              "cloud_cover_mid": [10, 0, 45, 89],
                              "cloud_cover_high": [50, 0, 50, 5],
                              "wind_gusts_10m": [40, 10, 31, None],
                              "weather_code": [99, 0, 97, None]}}
        with patch.object(s, "fetch", side_effect=[marine, weather, {}]) as fetch, \
                patch.object(s, "spot_rows", return_value=[]):
            digest = s.build(start + 600)
        self.assertIn("cloud_cover", fetch.call_args_list[1].args[1]["hourly"].split(","))
        self.assertIn("swell_wave_height", fetch.call_args_list[0].args[1]["hourly"].split(","))
        self.assertEqual(digest["sh"], "32,-1,41,-1")
        self.assertEqual(digest["cc"].split(","), ["0", "-1", "100"] + ["-1"] * (s.HOURS - 3))
        self.assertEqual(digest["cl"].split(",")[:4], ["-1", "4", "2", "-1"])
        self.assertEqual(digest["sd"].split(",")[:4], ["270", "-1", "310", "-1"])
        self.assertEqual(digest["wg"].split(",")[:4], ["10", "31", "-1", "-1"])
        self.assertEqual(digest["i1"], "|Surface|Unknown")
        self.assertEqual(digest["i2"], "|Wind|Unknown")
        self.assertEqual(digest["i4"], "!storm.heavy|Heavy storm|Next 3 h")


class Alerts(unittest.TestCase):
    def test_rip_needs_onshore_swell(self):
        self.assertEqual(s.rip_risk(1.2, 10, 280), "High")
        self.assertEqual(s.rip_risk(0.9, 7, 250), "Moderate")
        self.assertIsNone(s.rip_risk(1.6, 12, 90))
        self.assertIsNone(s.rip_risk(0.6, 7, 270))

    def test_priority_order(self):
        found = s.alerts(conditions(storm=s.strongest_storm([95]), gust=55, uv=9,
                                   month=7, rip="High"))
        self.assertEqual([a[0] for a in found], ["storm", "rip", "gust", "jelly", "uv"])

    def test_storm_variants(self):
        for codes, expected in [([97, 96], "storm.heavy"), ([95, 96], "storm.hail"),
                                ([97, 99], "storm.hail.heavy")]:
            self.assertEqual(s.alerts(conditions(storm=s.strongest_storm(codes)))[0][0], expected)
        self.assertIsNone(s.strongest_storm([None, 98, 65]))

    def test_uv_and_lifeguard_need_daylight(self):
        self.assertEqual(s.alerts(conditions(uv=10, daylight=False, wave=1.3)), [])
        found = [a[0] for a in s.alerts(conditions(wave=1.3))]
        self.assertEqual(found, ["lifeguard"])
        self.assertEqual(s.alerts(conditions(wave=1.3, month=7, hour=10, uv=3))[0][0], "jelly")

    def test_winter_runoff_without_shark_alert(self):
        found = [a[0] for a in s.alerts(conditions(rain48=12, month=1))]
        self.assertEqual(found, ["runoff"])

    def test_bottom_slots_fill_with_fallbacks(self):
        trend = ("trend.up", "Building", "1.1 m in 3 h")
        light = ("light.dark", "Dark", "Sunrise 06:38")
        self.assertEqual(s.bottom_slots([], [trend, light])[0], [trend, light])
        self.assertEqual(s.bottom_slots([], [None, None])[0][0][0], "clear")
        shown, more = s.bottom_slots([("storm", "Storm", "x"), ("rip", "Rip", "y"),
                                      ("gust", "Gusts", "z")], [trend])
        self.assertEqual([x[0] for x in shown], ["!storm", "!rip"])
        self.assertEqual(more, 1)
        shown, more = s.bottom_slots([("rip", "Rip", "x")], [trend, light])
        self.assertEqual([x[0] for x in shown], ["!rip", "trend.up"])

    def test_trend(self):
        self.assertEqual(s.trend([0.6, 0.6, 0.7, 0.9], 0)[0], "trend.up")
        self.assertEqual(s.trend([1.0, 0.9, 0.7], 0)[0], "trend.down")
        self.assertEqual(s.trend([0.6, 0.65, 0.7], 0)[0], "trend.steady")
        self.assertIsNone(s.trend([None, 0.6], 0))

    def test_daylight(self):
        suns = [(1000, 50000), (100000, 150000)]
        clock = lambda t: str(t)
        self.assertEqual(s.daylight(2000, suns, clock)[0], "light.day")
        self.assertEqual(s.daylight(49000, suns, clock)[0], "light.sunset")
        self.assertEqual(s.daylight(60000, suns, clock), ("light.dark", "Dark", "Rise 100000"))


class BestSpots(unittest.TestCase):
    def test_score_prefers_clean_long_period(self):
        clean = s.spot_score(1.8, 14, 285, 12, 105, 285)
        blown = s.spot_score(1.8, 14, 285, 30, 285, 285)
        self.assertGreater(clean, blown)
        self.assertIsNone(s.spot_score(0.3, 14, 285, 5, 90, 285))

    def test_two_picks_from_different_regions(self):
        rows = [{"name": "A", "region": "Europe", "score": 9},
                {"name": "B", "region": "Europe", "score": 8},
                {"name": "C", "region": "Hawaii", "score": 7},
                {"name": "D", "region": "Hawaii", "score": None}]
        self.assertEqual([r["name"] for r in s.best_spots(rows)], ["A", "C"])


if __name__ == "__main__":
    unittest.main()
