import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from urllib.error import URLError

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import prediction_digest as digest


def poly(event, token, **overrides):
    return dict(dict(question=f"Market {token}?", bestBid="0.86", bestAsk="0.89",
                     acceptingOrders=True, outcomes='["Yes","No"]', version="v2",
                     positionIds=[str(token), "999"], events=[{"id": event}]), **overrides)


def kalshi(event, volume):
    return dict(title=f"Kalshi {event}?", status="active", event_ticker=event,
                yes_bid_dollars="0.27", yes_ask_dollars="0.31", volume_24h_fp=volume)


class PredictionDigestTest(unittest.TestCase):
    def test_eligible_binary_quotes_only(self):
        self.assertEqual(digest.quote(poly("a", 123), 1)["token"], "123")
        legacy = poly("a", 123, version="v1", clobTokenIds='["456","999"]')
        self.assertEqual(digest.quote(legacy, 1)["token"], "456")
        for overrides in (dict(bestBid=None), dict(bestAsk="0.70"), dict(bestBid="0.78"),
                          dict(acceptingOrders=False), dict(outcomes='["No","Yes"]')):
            with self.subTest(overrides=overrides):
                self.assertIsNone(digest.quote(poly("a", 123, **overrides), 1))

    def test_selection_deduplicates_events_and_ranks_kalshi_numerically(self):
        rows = digest.select([poly("a", 1), poly("a", 2), poly("b", 3), poly("c", 4)],
                             [{"markets": [kalshi("x", "9"), kalshi("y", "100")]}])
        self.assertEqual([(row["venue"], row["group"]) for row in rows],
                         [(1, "a"), (1, "b"), (2, "y"), (1, "c")])

    def test_history_uses_samples_near_end_and_keeps_gaps(self):
        end = 100000
        start = end - 86400
        history = {"data": [
            {"timestamp": end - 17, "price": "0.875"},
            {"timestamp": start + 1790, "price": "0.3"},
            {"timestamp": start + 40, "price": "0.2"},
            {"timestamp": start + 7300, "price": "0.5"},
            {"timestamp": end + 1, "price": "0.99"},
        ]}
        rows = digest.select([poly("a", 1, question='Caf\u00e9\x00 "quote" ' * 10)], [])
        encoded = digest.build(rows, history, end, end)
        wire = json.loads(encoded)
        points = wire["history"]
        self.assertEqual(len(points), 100)
        self.assertEqual(points[:12], "07d0ffff1388")
        self.assertEqual(points[-8:], "ffff222e")
        self.assertTrue(wire["m0_title"].isascii() and wire["m0_title"].isprintable())
        self.assertLessEqual(len(wire["m0_title"]), digest.TITLE_BYTES)
        self.assertLessEqual(len(encoded.encode()), digest.MAX_DIGEST_BYTES)
        self.assertNotIn("history", json.loads(digest.build(rows, {"data": []}, end, end)))

    def test_upstream_failure_keeps_previous_digest(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory) / "prediction.json"
            out.write_bytes(b"previous")
            responses = [[poly("a", 1)], {"markets": []}, {"markets": []}, URLError("offline")]
            with patch.object(sys, "argv", ["prediction_digest", "--output", str(out)]), \
                    patch.object(digest, "read", side_effect=responses), \
                    patch("sys.stderr"), self.assertRaises(SystemExit) as error:
                digest.main()
            self.assertEqual(error.exception.code, 1)
            self.assertEqual(out.read_bytes(), b"previous")


if __name__ == "__main__":
    unittest.main()
