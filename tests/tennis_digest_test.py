"""Host tests for tools/tennis_digest.py helpers: python tests/tennis_digest_test.py"""
import os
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


class News(unittest.TestCase):
    def test_news_failure_is_not_fatal(self):
        def fake_get(path, attempts=3):
            if path == "news":
                raise OSError("news down")
            if path == "rankings":
                return {"rankings": [{"ranks": [{"current": 1, "points": 10000, "athlete": {
                    "id": "1", "shortname": "J. Sinner", "displayName": "Jannik Sinner"}}]}]}
            return {"events": []}

        with patch.object(t, "get", fake_get):
            digest = t.build(t.parse_time("2026-03-01T10:00Z"), set(), seed=1, state={})
        self.assertEqual(digest["story"], "No ATP news")


if __name__ == "__main__":
    unittest.main()
