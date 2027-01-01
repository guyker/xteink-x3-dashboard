"""Host tests for tools/tennis_digest.py helpers: python tests/tennis_digest_test.py"""
import os
import random
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
import tennis_digest as t  # noqa: E402


def side(*sets):
    """Linescores from (games, tiebreak or None) pairs."""
    return {"linescores": [dict(value=games, **({} if tb is None else {"tiebreak": tb}))
                           for games, tb in sets]}


class Rounds(unittest.TestCase):
    def test_short_names(self):
        self.assertEqual(t.round_short("First Round"), "R1")
        self.assertEqual(t.round_short("Second Round"), "R2")
        self.assertEqual(t.round_short("Round 3"), "R3")
        self.assertEqual(t.round_short("Round of 16"), "R16")
        self.assertEqual(t.round_short("Quarterfinals"), "QF")


class Scores(unittest.TestCase):
    def test_short_score_keeps_tiebreak(self):
        self.assertEqual(t.score_text(side((7, 5), (3, None)), side((6, 7), (6, None))),
                         "7-6(5) 3-6")

    def test_tiebreaks_dropped_before_sets(self):
        self.assertEqual(
            t.score_text(side((7, 5), (3, None), (7, 4), (2, None)),
                         side((6, 7), (6, None), (6, 7), (1, None))),
            "7-6 3-6 7-6 2-1")

    def test_oldest_sets_dropped_so_current_set_shows(self):
        score = t.score_text(side((6, None), (3, None), (6, None), (4, None), (2, None)),
                             side((4, None), (6, None), (4, None), (6, None), (1, None)))
        self.assertEqual(score, "3-6 6-4 4-6 2-1")
        self.assertLessEqual(len(score), t.SCORE_CHARS)


class Matches(unittest.TestCase):
    def test_undated_matches_left_out(self):
        event = {"groupings": [{"grouping": {"slug": "mens-singles"}, "competitions": [
            {"round": {"displayName": "Round 1"}},
            {"date": "2026-01-01T10:00Z", "round": {"displayName": "Round 1"}},
            {"round": {"displayName": "Qualifying 1st Round"}}]}]}
        self.assertEqual(len(t.singles(event)), 1)
        self.assertEqual(t.qualifying(event), [])


class QuietDays(unittest.TestCase):
    def test_empty_calendar_gives_quiet_context_without_rankings_or_news(self):
        def fake_get(path, attempts=3):
            self.assertNotEqual(path, "news")
            if path == "rankings":
                return {"rankings": [{"ranks": [{"current": 1, "points": 10000, "athlete": {
                    "id": "1", "shortname": "J. Sinner", "displayName": "Jannik Sinner"}}]}]}
            return {"events": []}

        with patch.object(t, "get", fake_get):
            digest = t.build(t.parse_time("2026-03-01T10:00Z"), set(), seed=1, state={})
        self.assertEqual(digest["e_name"], "Schedule pending")
        self.assertEqual(digest["p_title"], "TITLE OUTLOOK")
        self.assertEqual(digest["x_title"], "SEASON CONTEXT")


class Picks(unittest.TestCase):
    @staticmethod
    def match(key, stage, date, a, b, winner=None, status="STATUS_FINAL"):
        players = [{"id": k, "athlete": {"shortName": f"P. {k}"}} for k in (a, b)]
        if winner is not None:
            for p in players:
                p["winner"] = p["id"] == winner
        return {"id": key, "round": {"displayName": stage}, "date": date,
                "status": {"type": {"name": status, "state": "post" if winner else "pre",
                                    "completed": winner is not None}},
                "competitors": players}

    @staticmethod
    def event(*matches):
        return {"id": "154-2027", "name": "Australian Open", "major": True,
                "date": "2027-01-17T05:00Z",
                "groupings": [{"grouping": {"slug": "mens-singles"},
                               "competitions": matches}]}

    def test_projected_pick_excludes_confirmed_absence_and_tbd_slots(self):
        event = self.event(self.match("a", "Round 1", "2027-01-17T05:00Z", "-3", "-4"))
        ranks = {"3623": {"points": 12000, "rank": 1, "short": "J. Sinner"},
                 "3782": {"points": 8000, "rank": 2, "short": "C. Alcaraz"},
                 "2375": {"points": 8000, "rank": 3, "short": "A. Zverev"}}
        ctx = t.Context(t.parse_time("2027-01-01T15:00Z"), False, ranks,
                        [event], None, set(), 1)
        pick = t.prediction(ctx, event, [])
        self.assertEqual(pick["p_title"], "AO PICK")
        self.assertEqual(pick["p_path"], "Projected draw")
        self.assertEqual(pick["p_bars"], "Alcaraz:50,Zverev:50")

    def test_published_round_respects_completed_matches_and_pairings(self):
        date = "2027-01-29T05:00Z"
        matches = [self.match("a", "Semifinal", date, "1", "2", winner="2"),
                   self.match("b", "Semifinal", date, "3", "4"),
                   self.match("c", "Final", "2027-01-31T05:00Z", "2", "-3")]
        field = ["2", "3", "4"]
        opening = t.opening_round(matches, set(field))
        self.assertEqual(opening, [("2",), ("3", "4")])
        favored = {frozenset(("3", "4")): "3", frozenset(("2", "3")): "2"}
        title = t.tennis_pick.knockout_odds(
            field, lambda a, b: float(favored[frozenset((a, b))] == a), random.Random(0), opening)
        self.assertEqual(title, {"2": 1.0, "3": 0.0, "4": 0.0})

    def test_slam_rating_uses_completed_matches_on_the_right_surface(self):
        past = "2027-01-17T05:00Z"
        matches = [self.match("a", "Round 1", past, "1", "2", winner="1"),
                   self.match("b", "Round 1", past, "1", "2", winner="2",
                              status="STATUS_WALKOVER"),
                   self.match("c", "Round 2", "2027-01-20T05:00Z", "1", "2", winner="2")]
        event = self.event(*matches)
        ctx = t.Context(t.parse_time("2027-01-18T05:00Z"), True, {},
                        [event], None, set(), 1)
        history = {}
        t.absorb_pick_matches(ctx, [event], history)
        self.assertEqual(set(history), {"a"})
        ratings = t.tennis_pick.Ratings(history.values())
        strengths = ratings.strengths({"1": 1000, "2": 1000}, "hard")
        three = t.tennis_pick.match_probability(strengths, False)("1", "2")
        five = t.tennis_pick.match_probability(strengths, True)("1", "2")
        self.assertGreater(five, three)
        self.assertGreater(three, 0.5)

    def test_seeds_are_protected_by_round(self):
        field = t.tennis_pick.seeded_slots(list(range(1, 129)), random.Random(0))
        self.assertEqual(sorted(field), list(range(1, 129)))
        for size, seeds in ((4, 32), (8, 16), (16, 8), (32, 4), (64, 2)):
            for start in range(0, 128, size):
                self.assertEqual(sum(p <= seeds for p in field[start:start + size]), 1)

    def test_match_to_watch_uses_model_edge_and_excludes_placeholders(self):
        time = "2027-01-17T15:00Z"
        event = self.event(self.match("a", "Round 1", time, "1", "2"),
                           self.match("b", "Round 1", time, "1", "-3"))
        ranks = {"1": {"rank": 8, "points": 2600, "short": "P. 1"},
                 "2": {"rank": 18, "points": 2150, "short": "P. 2"}}
        ctx = t.Context(t.parse_time("2027-01-17T10:00Z"), True, ranks,
                        [event], None, set(), 1)
        watch = t.match_to_watch(ctx, [event])
        tile = t.event_tile(ctx, event, watch)
        self.assertEqual(tile["e_match"], "2 v 1")
        self.assertEqual(tile["e_title"], "MATCH WATCH")
        self.assertGreaterEqual(tile["e_edge"], 30)
        self.assertNotIn("e_score", tile)

    def test_biggest_title_swing_includes_eliminated_player(self):
        event = self.event()
        yesterday = {"target": event["id"], "model": t.PICK_MODEL, "day": "2027-01-25",
                     "chances": {"1": 32, "2": 28, "3": 15}, "projected": False}
        ctx = t.Context(t.parse_time("2027-01-26T10:00Z"), True, {},
                        [event], {"odds": yesterday}, set(), 1)
        trend, change = t.trend_text(ctx, event, [("1", 0.42), ("3", 0.19)],
                                    {"1": "A. First", "2": "B. Second", "3": "C. Third"},
                                    False, {"2"})
        self.assertEqual(trend, "+10")
        self.assertEqual(change, "Second -28pt OUT")

    def test_distinct_ranking_stakes_win_over_repeating_the_featured_player(self):
        time = "2027-01-17T15:00Z"
        event = self.event(self.match("a", "Round 1", time, "1", "2"))
        ctx = t.Context(t.parse_time("2027-01-17T10:00Z"), True, {},
                        [event], None, set(), 1)
        c = t.singles(event)[0]
        watch = event, c, *c["competitors"], 40
        pick = {"p_title": "AO ODDS"}
        duplicate = {"x_title": "TO DEFEND", "x_line": "P. 1"}
        distinct = {"x_title": "QUALIFIER RUN", "x_line": "P. 3"}
        with patch.object(t, "to_defend", return_value=duplicate), \
                patch.object(t, "qualifier_run", return_value=distinct):
            self.assertEqual(t.extra_tile(ctx, event, [event], [], pick, watch), distinct)


class Rankings(unittest.TestCase):
    def test_world_rank_comes_from_rankings_not_match_seed(self):
        player = {"id": "2383", "curatedRank": {"current": 1}}
        self.assertEqual(t.rank_of(player, {"2383": {"rank": 12}}), 12)
        self.assertEqual(t.rank_of(player, {}), t.UNRANKED)

    def test_empty_site_rankings_use_latest_core_snapshot(self):
        stem = f"{t.CORE}/leagues/atp"
        snapshot = f"{stem}/seasons/2026/types/2/weeks/52/rankings/1"
        data = {
            f"{stem}/rankings?limit=1": {"items": [{"$ref": snapshot}]},
            snapshot: {"lastUpdated": "2026-12-24T08:00Z", "ranks": [
                {"current": 1, "points": 10350, "athlete": {"$ref": f"{t.CORE}/athletes/2375"}}
            ]},
        }
        state = {"ranking_names": {"2375": "A. Zverev"}}
        with patch.object(t, "get", return_value={"rankings": []}), \
                patch.object(t, "fetch", side_effect=lambda url: data[url]):
            ranks = t.load_rankings(t.parse_time("2027-01-01T15:00Z"), False, [], state)
        self.assertEqual(ranks["2375"], {"rank": 1, "previous": 0, "points": 10350,
                                        "short": "A. Zverev"})


if __name__ == "__main__":
    unittest.main()
