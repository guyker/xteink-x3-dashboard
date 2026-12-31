import json
from datetime import datetime, timezone
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from urllib.error import URLError

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import prediction_digest as digest

NOW = 1_800_000_000
DAY = 86400
CONFIG = dict(mine=2, per_topic=1, exclude_tags=["crypto"], block_words=["affair"],
              min_days=3, min_price=300, max_price=9700, min_volume=5000,
              kalshi_min_volume=500, move_scale=5, hot_boost=2,
              topics=[{"code": 1, "tags": ["israel"]}, {"code": 3, "tags": ["fed"]},
                      {"code": 5, "tags": ["ai"]}])


def market(token, **overrides):
    return dict(dict(question=f"Market {token}?", bestBid="0.40", bestAsk="0.42",
                     acceptingOrders=True, outcomes='["Yes","No"]', version="v2",
                     positionIds=[str(token), "999"], endDate="2027-03-01T00:00:00Z",
                     volume24hr=1000, oneDayPriceChange="0.01"), **overrides)


def event(event_id, tags, volume, *markets, **overrides):
    token = sum(map(ord, event_id))
    return dict(dict(id=event_id, tags=[{"slug": tag} for tag in tags], volume24hr=volume,
                     title=f"Event {event_id}?", markets=list(markets) or [market(token)]),
                **overrides)


def kalshi(ticker, event_ticker, volume, **overrides):
    return dict(dict(title=f"Kalshi {ticker}?", status="active", ticker=ticker,
                     event_ticker=event_ticker, yes_bid_dollars="0.27", yes_ask_dollars="0.31",
                     previous_yes_bid_dollars="0.17", previous_yes_ask_dollars="0.21",
                     close_time="2027-03-01T00:00:00Z", volume_24h_fp=volume), **overrides)


def candidates(*events):
    return digest.poly_candidates(list(events), CONFIG, NOW)


class PredictionDigestTest(unittest.TestCase):
    def test_eligible_binary_quotes_only(self):
        self.assertEqual(digest.quote(market(123), 1)["token"], "123")
        legacy = market(123, version="v1", clobTokenIds='["456","999"]')
        self.assertEqual(digest.quote(legacy, 1)["token"], "456")
        for overrides in (dict(bestBid=None), dict(bestAsk="0.30"), dict(bestBid="0.20"),
                          dict(acceptingOrders=False), dict(outcomes='["No","Yes"]')):
            with self.subTest(overrides=overrides):
                self.assertIsNone(digest.quote(market(123, **overrides), 1))
        item = digest.quote(kalshi("K", "E", "900"), 2)
        self.assertEqual((item["change"], item["dollars"]), (10, 900 * 0.29))

    def test_filters_soon_extreme_and_blocked_markets(self):
        soon = (datetime.fromtimestamp(NOW + 2 * DAY, timezone.utc)
                .isoformat().replace("+00:00", "Z"))
        rows = candidates(
            event("a", ["israel"], 9000, market(1, endDate=soon), market(2, volume24hr=5)),
            event("b", ["israel"], 9000, market(3, bestBid="0.97", bestAsk="0.98")),
            event("c", ["ai"], 9000, market(4, question="Reported affairs?")),
            event("d", ["ai", "crypto"], 9000))
        self.assertEqual([(row["group"], row["topic"], row["volume"]) for row in rows],
                         [("a", 1, 9000), ("d", 0, 9000)])
        self.assertEqual(rows[0]["token"], "2")

    def test_mine_caps_topics_then_relaxes_and_hot_fills_the_rest(self):
        mine = candidates(event("i1", ["israel"], 90000), event("i2", ["israel"], 80000),
                          event("i3", ["israel"], 30000), event("f1", ["fed"], 10000))
        hot = candidates(event("h1", [], 60000), event("h2", ["ai"], 40000),
                         event("h3", [], 70000)) + mine
        rows, count = digest.select(mine, hot, CONFIG)
        # One per topic for FOR YOU; hot rows come from any topic, and the
        # configured topics' x2 boost puts the AI pick above busier markets.
        self.assertEqual(count, 2)
        self.assertEqual([row["group"] for row in rows], ["i1", "f1", "i2", "h2"])
        rows, count = digest.select(mine[:1] + mine[2:3], hot, CONFIG)
        self.assertEqual((count, [row["group"] for row in rows][:2]), (2, ["i1", "i3"]))

    def test_hot_volume_is_compared_within_each_venue(self):
        poly = [dict(venue=1, volume=v, change=0, topic=0) for v in (50000, 60000, 70000)]
        kal = [dict(venue=2, volume=v, change=0, topic=0) for v in (800, 900, 3000)]
        scale = digest.scales(poly + kal)
        self.assertEqual(scale, {1: 60000, 2: 900})
        best = max(poly + kal, key=lambda item: digest.heat(item, CONFIG, scale))
        self.assertEqual(best["volume"], 3000)

    def test_one_winner_events_show_the_leader_and_runner_up(self):
        outcomes = [market(1, groupItemTitle="No change", bestBid="0.08", bestAsk="0.09"),
                    market(2, groupItemTitle="25 bps hike", bestBid="0.90", bestAsk="0.91"),
                    market(3, groupItemTitle="Cut", bestBid="0.003", bestAsk="0.004")]
        row, = candidates(event("f", ["fed"], 90000, *outcomes, negRisk=True,
                                title="Fed decision in January?"))
        self.assertEqual((row["title"], row["out"], row["alt"], row["altp"], row["token"]),
                         ("Fed decision in January?", "25 bps hike", "No change", 850, "2"))
        dated = candidates(event("d", ["fed"], 90000, *outcomes))[0]
        self.assertNotIn("out", dated)

        markets = [kalshi("H", "FED-JAN", "700", yes_sub_title="Hike 25bps",
                          yes_bid_dollars="0.89", yes_ask_dollars="0.90"),
                   kalshi("M", "FED-JAN", "300", yes_sub_title="Fed maintains rate",
                          yes_bid_dollars="0.09", yes_ask_dollars="0.10"),
                   kalshi("C", "FED-JAN", "20", yes_sub_title="Cut 25bps",
                          yes_bid_dollars="0.001", yes_ask_dollars="0.002")]
        row, = digest.kalshi_candidates(
            [dict(title="Fed decision in Jan 2027?", mutually_exclusive=True, markets=markets)],
            "S", 3, CONFIG, NOW)
        self.assertEqual((row["title"], row["out"], row["alt"], row["volume"], row["ticker"]),
                         ("Fed decision in Jan 2027?", "Hike 25bps", "Fed maintains rate",
                          1020, "H"))
        row, = digest.kalshi_candidates([dict(markets=markets[:2])], "S", 3, CONFIG, NOW)
        self.assertEqual((row["ticker"], row.get("out")), ("H", None))

    def test_history_ends_at_the_current_midpoint_and_explains_hot_rows(self):
        end = NOW
        start = end - 8 * digest.STEP
        samples = [(start + 100, 2500), (start + 40, 2000), (end - 17, 8750), (end + 1, 9900)]
        slots = digest.history_points(samples, end)
        self.assertEqual(slots, [2000, None, None, None, None, None, None, None, 8750])
        self.assertEqual(digest.history_points(samples, end, 9000)[-1], 9000)
        self.assertEqual(digest.why(slots, CONFIG), digest.WHY_MOVE)
        self.assertEqual(digest.why([2000] + [None] * 7 + [2400], CONFIG), digest.WHY_VOLUME)
        self.assertEqual(digest.why([None] * 8 + [8750], CONFIG), digest.WHY_VOLUME)

    def test_wire_format_and_size(self):
        end = NOW
        slots = [2000] + [None] * 7 + [8750]
        rows, count = digest.select(candidates(event("i1", ["israel"], 90000, market(
            1, question='Caf\u00e9\x00 "quote" ' * 10))), [], CONFIG)
        rows[0]["why"] = digest.WHY_MOVE
        wire = json.loads(digest.build(rows, count, [slots], end))
        self.assertEqual(wire["v"], 2)
        self.assertEqual(wire["m0_hist"], "07d0" + "ffff" * 7 + "222e")
        self.assertEqual((wire["mine"], wire["m0_topic"], wire["m0_end"], wire["m0_vol"],
                          wire["m0_why"]), (1, 1, 1803859200, 90000, 1))
        self.assertNotIn("m0_out", wire)
        self.assertTrue(wire["m0_title"].isascii() and wire["m0_title"].isprintable())
        self.assertLessEqual(len(wire["m0_title"]), digest.TITLE_BYTES)
        self.assertNotIn("m0_hist", json.loads(digest.build(rows, count, [None], end)))
        full = dict(rows[0], title="x" * digest.TITLE_BYTES, out="y" * digest.LABEL_BYTES,
                    alt="z" * digest.LABEL_BYTES, altp=9999, dollars=2**40)
        encoded = digest.build([full] * digest.ROWS, 2, [slots] * digest.ROWS, end)
        self.assertLessEqual(len(encoded.encode()), digest.MAX_DIGEST_BYTES)
        self.assertEqual(json.loads(encoded)["m3_vol"], digest.MAX_VOLUME)

    def test_upstream_failure_keeps_previous_digest(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory) / "prediction.json"
            out.write_bytes(b"previous")
            config = Path(directory) / "config.json"
            config.write_text(json.dumps(CONFIG))
            with patch.object(sys, "argv", ["prediction_digest", "--output", str(out),
                                            "--config", str(config)]), \
                    patch.object(digest, "read", side_effect=URLError("offline")), \
                    patch("sys.stderr"), self.assertRaises(SystemExit) as error:
                digest.main()
            self.assertEqual(error.exception.code, 1)
            self.assertEqual(out.read_bytes(), b"previous")

    def test_new_marks_first_listings_only(self):
        rows = [dict(venue=1, group="a"), dict(venue=2, group="b")]
        state = digest.mark_new(rows, None, NOW)
        self.assertEqual([row["new"] for row in rows], [False, False])
        later = NOW + digest.NEW_SECONDS
        state["seen"]["1:old"] = [NOW - 3 * DAY, NOW - 3 * DAY]
        rows += [dict(venue=1, group="c"), dict(venue=1, group="old")]
        state = digest.mark_new(rows, state, later)
        self.assertEqual([row["new"] for row in rows], [False, False, True, True])
        self.assertEqual(state["seen"]["1:a"], [NOW, later])
        self.assertEqual(state["seen"]["1:old"], [later, later])

    def test_repository_config_loads(self):
        self.assertEqual(digest.load_config()["mine"], 2)


if __name__ == "__main__":
    unittest.main()
