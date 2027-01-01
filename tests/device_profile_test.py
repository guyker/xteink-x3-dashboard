import json
from pathlib import Path
import sys
import tempfile
import unittest
from zoneinfo import ZoneInfo

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import device_profile as device


class DeviceProfileTest(unittest.TestCase):
    def test_international_profile_and_stock_defaults(self):
        location, feeds, calendar, plan = device.load_profile(None)
        self.assertEqual(location["timezone"], "Asia/Jerusalem")
        self.assertEqual(calendar, "existing")
        self.assertFalse(feeds)
        example = device.ROOT / "device_profile.example.json"
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "device_profile.json"
            custom = json.loads(example.read_text(encoding="utf-8"))
            custom.pop("calendar")
            custom["feeds"] = {"surf": "https://example.test/surf.json"}
            custom["wake_schedule"] = json.loads(
                (device.ROOT / "wake_schedule.json").read_text(encoding="utf-8"))
            custom["wake_schedule"]["anchor_minute"] = 17
            path.write_text(json.dumps(custom), encoding="utf-8")
            location, feeds, calendar, custom_plan = device.load_profile(path)
        header = device.profile_header(location, feeds, calendar, [(device.FIRST, 0)],
                                       device.wake_schedule.generate(custom_plan))
        self.assertEqual(calendar, "off")
        self.assertIn("latitude=51.5074&longitude=-0.1278&timezone=Europe%2FLondon", header)
        self.assertIn('X3_SURF_URL "https://example.test/surf.json"', header)
        self.assertIn("ANCHOR_MINUTE = 17;", device.wake_schedule.generate(custom_plan))
        self.assertNotEqual(plan, custom_plan)

    def test_rejects_bad_inputs(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile.json"
            for profile in ({"location": {}}, {"feeds": {"surf": "https://site.test/?key=test"}},
                            {"feeds": {"surf": "https://user:pass@site.test/feed.json"}},
                            {"location": dict(device.DEFAULT_LOCATION, latitude=91)}):
                with self.subTest(profile=profile):
                    path.write_text(json.dumps(profile), encoding="utf-8")
                    with self.assertRaises(ValueError):
                        device.load_profile(path)

    def test_wifi_input_is_explicit_and_never_uses_example(self):
        self.assertIn(b"PICSimLabWifi", device.wifi_header(None))
        with self.assertRaises(ValueError):
            device.wifi_header(device.ROOT / "src" / "wifi_config.example.h")
        with tempfile.TemporaryDirectory() as directory:
            wifi = Path(directory) / "wifi.h"
            wifi.write_text('#pragma once\nstatic const char *WIFI_SSID = "synthetic";\n'
                            'static const char *WIFI_PASSWORD = "not-a-secret";\n', encoding="utf-8")
            self.assertIn(b'"not-a-secret"', device.wifi_header(wifi))
            self.assertNotIn(b'"not-a-secret"', device.wifi_header(None))

    def test_time_zone_transitions(self):
        london = device.transitions(ZoneInfo("Europe/London"))
        self.assertIn((1806195600, 60), london)
        self.assertIn((1824944400, 0), london)
        self.assertEqual(device.transitions(ZoneInfo("Asia/Kathmandu")), [(device.FIRST, 345)])


if __name__ == "__main__":
    unittest.main()
