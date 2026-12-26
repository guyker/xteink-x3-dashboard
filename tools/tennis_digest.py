"""Build tennis.json, the ATP digest shown on the X3 Sport dashboard.

Reads ESPN's public (undocumented) ATP endpoints and writes one small, flat,
ASCII-only JSON object that the firmware parses (see src/sport.h):

  story        newest ATP headline
  e_*          tile 1: the next tournament and its defending champion, or
               during one its featured match with seeds and a live score;
               in a Grand Slam the day of the fortnight and the matches
               left; between seasons the next season's start
  p_*          tile 2: title chances for the next notable tournament: the
               top three as bars, the change since yesterday and the
               favourite's path to the title
  x_*          tile 3: the week's biggest upset with its score, else an
               upset watch, else a fact that changes daily: a marathon
               match, 6-0 sets, a comeback from two sets down, the tiebreak
               leader, the biggest ranking climber, the No. 1's lead or the
               top-4 ladder (between seasons the year-end top 4)
  segments     surface season strip, days of the year
  markers      Grand Slams and the ATP Finals on the strip
  winners      their champions this season, as 3-letter tags
  note         bottom line, a different one each hour: on this day, a
               player's birthday, a notable result of the last day, the next
               Grand Slam and the model's record

Title chances are a simple v1 model, not betting odds: each match is won with
probability p = 1 / (1 + (points_b / points_a) ** 0.9) from ranking points, and
the remaining field is simulated as a randomly drawn knockout 4000 times. The
ATP Finals are simulated as two round-robin groups and semi-finals; results
already played in the groups are not counted.

The trend, the model's record and the season's winners need earlier runs:
--state reads and rewrites a small JSON file, which the workflow keeps on
GitHub Pages next to tennis.json. Without it they start again from nothing
(the winners are then fetched again from ESPN).

The keys and their size limits are listed at the top of src/sport.h; change
both together.

Usage: python tools/tennis_digest.py --output site/tennis.json --state site/state.json
Optional favourite players (last names, comma separated) are featured first:
  TENNIS_FAVOURITES="Sinner,Alcaraz"
Standard library only.
"""
import argparse
import json
import math
import os
import random
import re
import sys
import time
import unicodedata
import urllib.request
from datetime import date, datetime, timedelta, timezone

BASE = "https://site.api.espn.com/apis/site/v2/sports/tennis/atp"
SIMULATIONS = 4000
EXPONENT = 0.9

# Known tournaments: name keyword -> (short name, category, surface).
TOURNAMENTS = [
    ("Australian Open", ("Australian Open", "Grand Slam", "hard")),
    ("Roland Garros", ("Roland Garros", "Grand Slam", "clay")),
    ("French Open", ("Roland Garros", "Grand Slam", "clay")),
    ("Wimbledon", ("Wimbledon", "Grand Slam", "grass")),
    ("US Open", ("US Open", "Grand Slam", "hard")),
    ("Next Gen", ("Next Gen Finals", "Exhibition", "indoor")),
    ("ATP Finals", ("ATP Finals", "Finals", "indoor")),
    ("Indian Wells", ("Indian Wells", "Masters 1000", "hard")),
    ("BNP Paribas Open", ("Indian Wells", "Masters 1000", "hard")),
    ("Miami", ("Miami", "Masters 1000", "hard")),
    ("Monte", ("Monte Carlo", "Masters 1000", "clay")),
    ("Madrid", ("Madrid", "Masters 1000", "clay")),
    ("Internazionali", ("Rome", "Masters 1000", "clay")),
    ("Italian Open", ("Rome", "Masters 1000", "clay")),
    ("National Bank", ("Canada", "Masters 1000", "hard")),
    ("Canadian Open", ("Canada", "Masters 1000", "hard")),
    ("Cincinnati", ("Cincinnati", "Masters 1000", "hard")),
    ("Western & Southern", ("Cincinnati", "Masters 1000", "hard")),
    ("Shanghai", ("Shanghai", "Masters 1000", "hard")),
    ("Paris Masters", ("Paris", "Masters 1000", "indoor")),
    ("Rolex Paris", ("Paris", "Masters 1000", "indoor")),
    ("Rotterdam", ("Rotterdam", "ATP 500", "indoor")),
    ("ABN AMRO", ("Rotterdam", "ATP 500", "indoor")),
    ("Rio", ("Rio", "ATP 500", "clay")),
    ("Qatar", ("Doha", "ATP 500", "hard")),
    ("Dubai", ("Dubai", "ATP 500", "hard")),
    ("Mexican Open", ("Acapulco", "ATP 500", "hard")),
    ("Barcelona", ("Barcelona", "ATP 500", "clay")),
    ("Munich", ("Munich", "ATP 500", "clay")),
    ("Halle", ("Halle", "ATP 500", "grass")),
    ("Terra Wortmann", ("Halle", "ATP 500", "grass")),
    ("Queen", ("Queen's", "ATP 500", "grass")),
    ("Hamburg", ("Hamburg", "ATP 500", "clay")),
    ("Citi Open", ("Washington", "ATP 500", "hard")),
    ("Mubadala Citi", ("Washington", "ATP 500", "hard")),
    ("China Open", ("Beijing", "ATP 500", "hard")),
    ("Japan Open", ("Tokyo", "ATP 500", "hard")),
    ("Erste Bank", ("Vienna", "ATP 500", "indoor")),
    ("Swiss Indoors", ("Basel", "ATP 500", "indoor")),
    ("Brisbane", ("Brisbane", "ATP 250", "hard")),
    ("Hong Kong", ("Hong Kong", "ATP 250", "hard")),
    ("ASB Classic", ("Auckland", "ATP 250", "hard")),
    ("Adelaide", ("Adelaide", "ATP 250", "hard")),
]
PRIORITY = {"Grand Slam": 5, "Finals": 4, "Masters 1000": 3, "ATP 500": 2, "ATP 250": 1}
SLAM_ABBREVIATIONS = {"Australian Open": "AO", "Roland Garros": "RG",
                      "Wimbledon": "WIM", "US Open": "USO", "ATP Finals": "FINALS"}
SLAM_NAMES = {"AO": "Australian Open", "RG": "Roland Garros", "WIM": "Wimbledon",
              "USO": "US Open"}
# Approximate first main-draw days of the year; replaced by ESPN dates when known.
DEFAULT_MARKERS = {"AO": 18, "RG": 145, "WIM": 181, "USO": 236, "FINALS": 313}
SEGMENTS = "hard:1-90,clay:91-160,grass:161-195,hard:196-280,indoor:281-327"
UNRANKED = 999
# Hours from UTC at each Grand Slam, to count the days of the fortnight.
VENUE_OFFSET = {"Australian Open": 11, "Roland Garros": 2, "Wimbledon": 1, "US Open": -4}
NOTE_LIMIT = 60      # Characters on the bottom line (the device also cuts to fit).
LINE_CHARS = 18      # About the characters of a tile line at 12 pt.
TREND_FROM = 2       # Smallest change in a title chance shown, percentage points.

# Men's tennis history for the bottom line: (month, day) -> [(year, text)].
ON_THIS_DAY = {
    (1, 26): [(2014, "Wawrinka beat Nadal for the AO title"),
              (2025, "Sinner beat Zverev for the AO title")],
    (1, 28): [(2024, "Sinner won his first Slam at the AO")],
    (1, 29): [(2012, "Djokovic beat Nadal in a 5h53m final"),
              (2017, "Federer beat Nadal in the AO final")],
    (1, 30): [(2022, "Nadal won the AO from two sets down")],
    (6, 5): [(2005, "Nadal won his first Roland Garros"),
             (2016, "Djokovic won RG to hold all 4 Slams")],
    (6, 6): [(1999, "Agassi won RG from two sets down")],
    (6, 7): [(2009, "Federer won RG for a career Slam"),
             (2015, "Wawrinka beat Djokovic in the RG final")],
    (6, 8): [(2025, "Alcaraz saved 3 title points v Sinner")],
    (6, 24): [(2010, "Isner beat Mahut 70-68 in the 5th set")],
    (7, 5): [(1980, "Borg beat McEnroe at Wimbledon"),
             (2009, "Federer beat Roddick 16-14 in the 5th")],
    (7, 6): [(2003, "Federer won his first Slam"),
             (2008, "Nadal beat Federer at Wimbledon")],
    (7, 7): [(2013, "Murray won Wimbledon")],
    (7, 9): [(2001, "Wildcard Ivanisevic won Wimbledon")],
    (7, 13): [(2018, "Anderson beat Isner in a 6h36m semi"),
              (2025, "Sinner won his first Wimbledon")],
    (7, 14): [(2019, "Djokovic beat Federer at Wimbledon")],
    (7, 16): [(2023, "Alcaraz beat Djokovic at Wimbledon")],
    (8, 4): [(2024, "Djokovic won Olympic gold in Paris")],
    (9, 7): [(2025, "Alcaraz beat Sinner for the US Open")],
    (9, 8): [(2002, "Sampras won the USO in his last match"),
             (2024, "Sinner won his first US Open")],
    (9, 10): [(2000, "Safin beat Sampras for the US Open"),
              (2023, "Djokovic won his 24th Slam")],
    (9, 11): [(2022, "Alcaraz won the USO to become No. 1")],
    (9, 12): [(2021, "Medvedev beat Djokovic for the USO")],
}
# Birthdays: (month, day) -> [(last name, year)]. Active players are shown
# while they are in the top 100; LEGENDS always.
BIRTHDAYS = {
    (1, 20): [("Tiafoe", 1998)], (2, 11): [("Medvedev", 1996), ("Hurkacz", 1997)],
    (2, 17): [("de Minaur", 1999)], (3, 3): [("Musetti", 2002)],
    (4, 11): [("Rune", 2003)], (4, 20): [("Zverev", 1997)],
    (5, 5): [("Alcaraz", 2003)], (5, 15): [("Murray", 1987)],
    (5, 16): [("Dimitrov", 1991)], (5, 17): [("Paul", 1997)],
    (5, 21): [("Khachanov", 1996)], (5, 22): [("Djokovic", 1987)],
    (6, 3): [("Nadal", 1986)], (6, 12): [("Fils", 2004)],
    (8, 8): [("Federer", 1981), ("Auger-Aliassime", 2000)],
    (8, 12): [("Tsitsipas", 1998)], (8, 16): [("Sinner", 2001)],
    (8, 21): [("Fonseca", 2006)], (9, 1): [("Mensik", 2005), ("Monfils", 1986)],
    (10, 20): [("Rublev", 1997)], (10, 22): [("Shelton", 2002)],
    (10, 28): [("Fritz", 1997)], (11, 8): [("Lehecka", 2001)],
    (11, 22): [("Draper", 2001)], (12, 22): [("Ruud", 1998)],
}
LEGENDS = {"Federer", "Nadal", "Murray", "Djokovic"}


def get(path, attempts=3):
    request = urllib.request.Request(f"{BASE}/{path}",
                                     headers={"User-Agent": "xteink-x3-dashboard"})
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                return json.load(response)
        except (OSError, ValueError) as error:  # URLError, timeouts, bad JSON.
            if attempt == attempts - 1:
                raise
            print(f"{path}: {error}; retrying", file=sys.stderr)
            time.sleep(10 * (attempt + 1))


def ascii_text(text, limit=None):
    for a, b in (("\u2018", "'"), ("\u2019", "'"), ("\u201c", '"'), ("\u201d", '"'),
                 ("\u2013", "-"), ("\u2014", "-"), ("\u2026", "...")):
        text = text.replace(a, b)
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode()
    text = re.sub(r"\s+", " ", text).strip()
    if limit and len(text) > limit:
        text = text[:limit - 3].rsplit(" ", 1)[0].rstrip(",;:-") + "..."
    return text


def parse_time(value):
    return datetime.strptime(value, "%Y-%m-%dT%H:%MZ").replace(tzinfo=timezone.utc)


def last_name(short):
    """'A. de Minaur' -> 'de Minaur'."""
    short = ascii_text(short or "")
    return short.split(". ", 1)[1] if ". " in short else short


def tag_of(name):
    """3-letter tag of a last name: 'Sinner' -> 'SIN', 'de Minaur' -> 'MIN'."""
    word = re.sub("[^A-Za-z]", "", (name or "").split(" ")[-1])
    return word[:3].upper()


def tournament_info(event):
    name = event.get("name", "")
    for keyword, info in TOURNAMENTS:
        if keyword.lower() in name.lower():
            return info
    city = ascii_text(event.get("venue", {}).get("displayName", "").split(",")[0])
    short = ascii_text(re.split(r" presented by | powered by ", name)[0])
    month = parse_time(event["date"]).month
    surface = ("hard" if month <= 3 else "clay" if month <= 5 else "grass" if month == 6
               else "hard" if month <= 9 else "indoor")
    return (city or short, "ATP", surface)


def start_date(event):
    # ESPN dates start at US Eastern midnight (05:00Z).
    return (parse_time(event["date"]) - timedelta(hours=5)).date()


def singles(event):
    for grouping in event.get("groupings", []):
        if grouping.get("grouping", {}).get("slug") == "mens-singles":
            return [c for c in grouping.get("competitions", [])
                    if "qualif" not in c.get("round", {}).get("displayName", "").lower()]
    return []


def main_start_date(event):
    """First main-draw day in local time. ESPN's event dates of the Grand
    Slams include the qualifying week, so without a draw add a week."""
    offset = timedelta(hours=VENUE_OFFSET.get(tournament_info(event)[0], 0))
    dates = [parse_time(c["date"]) for c in singles(event) if c.get("date")]
    if dates:
        return (min(dates) + offset).date()
    return start_date(event) + timedelta(days=7 if event.get("major") else 0)


def athlete_key(competitor):
    return (competitor.get("athlete") or {}).get("id") or competitor.get("id")


def rank_of(competitor, ranks):
    current = (competitor.get("curatedRank") or {}).get("current")
    if current:
        return int(current)
    entry = ranks.get(athlete_key(competitor))
    return entry["rank"] if entry else UNRANKED


def status(competition, now, replay):
    """(state, completed); in a replay, matches after `now` are still to play."""
    kind = competition["status"]["type"]
    if replay and parse_time(competition["date"]) > now:
        return "pre", False
    return kind["state"], bool(kind["completed"])


def round_name(competition):
    return ascii_text(competition.get("round", {}).get("displayName", ""))


def fitting(*options):
    """The first option short enough for a tile line, else the last one."""
    return next((o for o in options if len(o) <= LINE_CHARS), options[-1])


def round_short(name):
    table = {"Quarterfinal": "QF", "Quarterfinals": "QF", "Semifinal": "SF",
             "Semifinals": "SF", "Final": "F", "Group Stage": "Group"}
    return table.get(name, re.sub(r"Round (\d)", r"R\1", name))


def score_text(first, second):
    """Set scores from `first`'s side, e.g. '7-6(5) 3-6 6-4'."""
    sets = []
    for a, b in zip(first.get("linescores", []), second.get("linescores", [])):
        x, y = int(a.get("value", 0)), int(b.get("value", 0))
        text = f"{x}-{y}"
        if "tiebreak" in a and "tiebreak" in b and {x, y} == {6, 7}:
            text += f"({min(int(a['tiebreak']), int(b['tiebreak']))})"
        sets.append(text)
    return " ".join(sets)


def seeds_of(event):
    """Seeds by full name, from the result notes, e.g. '(16) Jakub Mensik (CZE) bt'."""
    seeds = {}
    for c in singles(event):
        for note in c.get("notes", []):
            for seed, name in re.findall(r"\((\d+)\) ([^()]+?) \([A-Z]{3}\)",
                                         note.get("text", "")):
                seeds[ascii_text(name)] = int(seed)
    return seeds


def win_probability(points_a, points_b):
    return 1 / (1 + (points_b / points_a) ** EXPONENT)


def play(a, b, rng):
    return a if rng.random() < win_probability(a[1], b[1]) else b


def simulate(field, rng):
    """field: list of (key, points). Returns {key: title chance}."""
    if len(field) == 8:
        return simulate_finals(field, rng)
    wins = dict.fromkeys((key for key, _ in field), 0)
    for _ in range(SIMULATIONS):
        players = field[:]
        rng.shuffle(players)
        while len(players) > 1:
            survivors = []
            if len(players) % 2:  # A bye for the highest ranked player.
                best = max(players, key=lambda p: p[1])
                players.remove(best)
                survivors.append(best)
            for a, b in zip(players[0::2], players[1::2]):
                survivors.append(play(a, b, rng))
            players = survivors
        wins[players[0][0]] += 1
    return {key: count / SIMULATIONS for key, count in wins.items()}


def simulate_finals(field, rng):
    """The ATP Finals: two round-robin groups of four (seeds 1 and 2 apart,
    then 3-4, 5-6 and 7-8 drawn one into each group); the top two of each
    group play crossed semi-finals. Ties on wins are drawn at random."""
    seeds = sorted(field, key=lambda p: -p[1])
    wins = dict.fromkeys((key for key, _ in field), 0)
    for _ in range(SIMULATIONS):
        groups = [[seeds[0]], [seeds[1]]]
        for pair in range(2, 8, 2):
            drawn = seeds[pair:pair + 2]
            rng.shuffle(drawn)
            groups[0].append(drawn[0])
            groups[1].append(drawn[1])
        qualifiers = []
        for group in groups:
            record = dict.fromkeys(group, 0)
            for i in range(4):
                for j in range(i + 1, 4):
                    record[play(group[i], group[j], rng)] += 1
            ranked = sorted(group, key=lambda p: (-record[p], rng.random()))
            qualifiers.append(ranked[:2])
        (a1, a2), (b1, b2) = qualifiers
        champion = play(play(a1, b2, rng), play(b1, a2, rng), rng)
        wins[champion[0]] += 1
    return {key: count / SIMULATIONS for key, count in wins.items()}


class Context:
    """What every tile needs: the time, rankings, events and kept state."""

    def __init__(self, now, replay, ranks, events, state, favourites, seed):
        self.now, self.replay, self.ranks, self.events = now, replay, ranks, events
        self.state, self.favourites, self.seed = state, favourites, seed
        positive = [r["points"] for r in ranks.values() if r["points"] > 0]
        self.floor_points = min(positive, default=2.0) / 2

    def points(self, competitor):
        entry = self.ranks.get(athlete_key(competitor))
        return entry["points"] if entry and entry["points"] > 0 else self.floor_points

    def rank(self, competitor):
        return rank_of(competitor, self.ranks)

    def state_of(self, competition):
        return status(competition, self.now, self.replay)[0]

    def done(self, competition):
        return status(competition, self.now, self.replay)[1]

    def results(self, hours):
        """(event, competition, winner, loser) completed in the last `hours`."""
        since = self.now - timedelta(hours=hours)
        for event in self.events:
            for c in singles(event):
                players = c.get("competitors", [])
                if (len(players) != 2 or not all(p.get("athlete") for p in players)
                        or not self.done(c) or not since <= parse_time(c["date"]) <= self.now):
                    continue
                winner = next((p for p in players if p.get("winner")), None)
                loser = next((p for p in players if p.get("winner") is False), None)
                if winner and loser:
                    yield event, c, winner, loser

    def final_winner(self, event):
        for c in singles(event):
            if round_name(c) == "Final" and self.done(c):
                winner = next((p for p in c.get("competitors", []) if p.get("winner")), None)
                if winner and winner.get("athlete"):
                    return winner
        return None


def name_of(competitor):
    return last_name(competitor["athlete"].get("shortName"))


def previous_champion(event):
    for winner in event.get("previousWinners") or []:
        if (winner.get("type") or {}).get("slug") == "mens-singles":
            return last_name(winner.get("shortDisplayName") or winner.get("displayName"))
    return ""


def off_season(now, current, events):
    """Between the season's end (no tournament running from 20 November) and
    the first tournament of January."""
    if current:
        return False
    if now.month == 12 or (now.month == 11 and now.day >= 20):
        return True
    return now.month == 1 and not any(
        parse_time(e["date"]).year == now.year and parse_time(e["date"]) <= now for e in events)


def event_tile(ctx, lead, current, upcoming, season_break):
    tile = {"e_title": "NEXT", "e_name": "No events", "e_sub": "", "e_start": "",
            "e_surface": "", "e_round": "", "e_match": "", "e_match_utc": 0, "e_more": "",
            "e_score": "", "e_champ": "", "e_left": 0, "e_total": 0}
    if not lead:
        return tile
    short, category, surface = tournament_info(lead)
    first_day = main_start_date(lead)
    tile.update(e_name=short, e_sub=category, e_surface=surface, e_start=first_day.isoformat())
    ongoing = lead in current
    if ongoing:
        tile["e_title"] = "NOW"
        others = [tournament_info(e)[0] for e in current[1:]]
    else:
        if season_break:
            tile["e_title"] = "SEASON START"
        others = [tournament_info(e)[0] for e in upcoming[1:]
                  if abs((start_date(e) - start_date(lead)).days) <= 3]
        champion = previous_champion(lead)
        if champion:
            tile["e_champ"] = champion
    if others:
        tile["e_more"] = "+ " + ", ".join(others[:3])
    if not ongoing:
        return tile

    matches = singles(lead)
    if category == "Grand Slam":
        today = (ctx.now + timedelta(hours=VENUE_OFFSET.get(short, 0))).date()
        last_day = (parse_time(lead["endDate"]) - timedelta(hours=5)).date()
        day, days = (today - first_day).days + 1, (last_day - first_day).days + 1
        if day < 1:
            tile["e_title"] = "QUALIFYING"
        elif day <= days <= 16:
            tile["e_title"] = f"DAY {day} OF {days}"
            first_round = [c for c in matches if round_name(c) in ("Round 1", "First Round")]
            total = 2 * len(first_round) - 1 if first_round else len(matches)
            tile["e_total"] = total
            tile["e_left"] = max(0, total - sum(1 for c in matches if ctx.done(c)))

    playable = [c for c in matches
                if ctx.state_of(c) in ("pre", "in") and len(c.get("competitors", [])) == 2
                and all(p.get("athlete") for p in c["competitors"])]
    if not playable:
        return tile

    def favourite(c):
        return any(name_of(p).lower() in ctx.favourites for p in c["competitors"])

    # A favourite's next match; else among the live matches or those starting
    # within an hour of the next one, the best ranked pair.
    pool = sorted((c for c in playable if favourite(c)), key=lambda c: c["date"])[:1]
    if not pool:
        live = [c for c in playable if ctx.state_of(c) == "in"]
        pool = live or sorted(playable, key=lambda c: c["date"])
        first = parse_time(pool[0]["date"])
        pool = [c for c in pool if parse_time(c["date"]) <= first + timedelta(hours=1)]
    featured = min(pool, key=lambda c: sum(ctx.rank(p) for p in c["competitors"]))
    seeds = seeds_of(lead)

    def label(p, seed_first):
        seed = seeds.get(ascii_text(p["athlete"].get("displayName", "")))
        if not seed:
            return name_of(p)
        return f"[{seed}] {name_of(p)}" if seed_first else f"{name_of(p)} [{seed}]"

    a, b = featured["competitors"]
    live = ctx.state_of(featured) == "in"
    name = round_name(featured)
    tile.update(e_match=f"{label(a, True)} v {label(b, False)}",
                e_match_utc=int(parse_time(featured["date"]).timestamp()),
                e_round=f"{round_short(name)} - live" if live else name)
    if live:
        tile["e_score"] = score_text(a, b)
    rest = sum(1 for c in playable if parse_time(c["date"]) <= ctx.now + timedelta(hours=12)
               and c is not featured)
    if rest > 0 and not others:
        tile["e_more"] = f"+{rest} more today"
    return tile


def rounds_of(event):
    """Main-draw round names in playing order."""
    first = {}
    for c in singles(event):
        first.setdefault(round_name(c), c["date"])
        first[round_name(c)] = min(first[round_name(c)], c["date"])
    return sorted(first, key=first.get)


def path_text(ctx, target, leader, ongoing, field_size):
    """How far the favourite is from the title."""
    category = tournament_info(target)[1]
    rounds = rounds_of(target)
    played = [c for c in singles(target) if leader in [athlete_key(p) for p in c["competitors"]]]
    for c in sorted(played, key=lambda c: c["date"]):
        if ctx.state_of(c) in ("pre", "in") and ongoing:
            opponent = next((p for p in c["competitors"]
                             if athlete_key(p) != leader and p.get("athlete")), None)
            verb = "Now" if ctx.state_of(c) == "in" else "Next"
            stage = round_short(round_name(c))
            if not opponent:
                return f"{verb}: {stage}"
            return fitting(f"{verb}: {stage} v {name_of(opponent)}",
                           f"{stage} v {name_of(opponent)}", f"v {name_of(opponent)}")
    if category == "Finals":
        return "In the group stage" if ongoing else "Group, then SF, final"
    if rounds and "Final" in rounds:
        if played:
            done = [r for r in rounds if any(round_name(c) == r and ctx.done(c) for c in played)]
            start = rounds.index(done[-1]) + 1 if ongoing and done else rounds.index(
                round_name(min(played, key=lambda c: c["date"])))
        else:
            start = 0
        wins = len(rounds) - start
    else:
        wins = max(1, math.ceil(math.log2(max(2, field_size))))
    if ongoing:
        return f"{wins} more wins" if wins > 1 else "1 more win"
    return f"Needs {wins} wins"


def trend_text(ctx, target, chances):
    """Change in the favourite's chance since the last run of yesterday."""
    if ctx.state is None:
        return ""
    today = ctx.now.date().isoformat()
    odds = ctx.state.get("odds") or {}
    if odds.get("target") != target.get("id"):
        odds = {"target": target.get("id"), "day": today, "chances": {}, "previous": {}}
    if odds.get("day") != today:
        odds["previous"], odds["day"] = odds.get("chances", {}), today
    odds["chances"] = {key: round(chance * 100) for key, chance in chances[:16]}
    ctx.state["odds"] = odds
    leader, chance = chances[0]
    before = odds.get("previous", {}).get(leader)
    if before is None:
        return ""
    change = round(chance * 100) - before
    return f"{change:+d}" if abs(change) >= TREND_FROM else ""


def record_pick(ctx, target, label, leader, name, ongoing):
    """Keeps the favourite before each tournament starts (or on its first
    day) so its winner can be compared later."""
    if ctx.state is None:
        return
    picks = ctx.state.setdefault("picks", {})
    key = str(target.get("id"))
    if not ongoing or key not in picks:
        picks[key] = {"label": label, "season": main_start_date(target).year,
                      "pick": leader, "name": name, "winner": None,
                      "ends": target.get("endDate", "")}


def pick_tile(ctx, lead, current, upcoming):
    slams = [e for e in current + upcoming
             if tournament_info(e)[1] in ("Grand Slam", "Finals")
             and start_date(e) <= (ctx.now + timedelta(days=45)).date()]
    target = slams[0] if slams else lead
    if target:
        category = tournament_info(target)[1]
        ongoing = target in current
        champion = ctx.final_winner(target) if ongoing else None
        if champion:
            final = next(c for c in singles(target) if round_name(c) == "Final")
            loser = next(p for p in final["competitors"] if p is not champion)
            return {"p_title": "CHAMPION", "p_big": f"#{ctx.rank(champion)}",
                    "p_line": ascii_text(champion["athlete"].get("shortName") or ""),
                    "p_detail": fitting(f"beat {name_of(loser)} in the final",
                                        f"beat {name_of(loser)}"),
                    "p_bars": "", "p_trend": "", "p_path": score_text(champion, loser)}
        alive = {}  # Athlete id -> (short name, points).
        lost = set()
        knockout = set()  # Players in knockout rounds of a round-robin event.
        for c in singles(target):
            name = round_name(c).lower()
            round_robin = "robin" in name or "group" in name
            # A replay must not know knockout line-ups decided after `now`.
            known = not ctx.replay or parse_time(c["date"]) <= ctx.now
            for p in c.get("competitors", []):
                if not p.get("athlete"):
                    continue
                key = athlete_key(p) or p["athlete"].get("shortName")
                alive[key] = (ascii_text(p["athlete"].get("shortName") or ""), ctx.points(p))
                if not round_robin and known and category == "Finals":
                    knockout.add(key)
                # A round-robin loss does not knock a player out.
                if ctx.done(c) and p.get("winner") is False and not round_robin:
                    lost.add(key)
        names = {key: name for key, (name, _) in alive.items()}
        field = [(key, pts) for key, (_, pts) in alive.items()
                 if key not in lost and (not knockout or key in knockout)]
        if not ongoing and len(alive) < 32:  # No full draw yet.
            size = 128 if category == "Grand Slam" else 8 if category == "Finals" else 0
            top = [(key, r) for key, r in ctx.ranks.items() if r["rank"] <= size]
            names = {key: r["short"] for key, r in top}
            field = [(key, r["points"]) for key, r in top]
        if len(field) >= 2:
            rng = random.Random(ctx.seed if ctx.seed is not None else str(target.get("id")))
            chances = sorted(simulate(field, rng).items(), key=lambda kv: -kv[1])
            short = tournament_info(target)[0]
            label = SLAM_ABBREVIATIONS.get(short, short.upper()[:10])
            leader = chances[0][0]
            detail = ", ".join(f"{last_name(names[k])} {round(c * 100)}%" for k, c in chances[1:3])
            if len(detail) > 22 and len(chances) > 1:  # About a tile's width.
                detail = f"then {last_name(names[chances[1][0]])} {round(chances[1][1] * 100)}%"
            record_pick(ctx, target, label, leader, last_name(names[leader]), ongoing)
            return {"p_title": "TITLE ODDS" if ongoing else f"{label} PICK",
                    "p_big": f"{round(chances[0][1] * 100)}%",
                    "p_line": names[leader],
                    "p_detail": detail,
                    "p_bars": ",".join(f"{last_name(names[k])}:{round(c * 100)}"
                                       for k, c in chances[:3]),
                    "p_trend": trend_text(ctx, target, chances),
                    "p_path": path_text(ctx, target, leader, ongoing, len(field))}
    top = min(ctx.ranks.values(), key=lambda r: r["rank"])
    return {"p_title": "WORLD NO. 1", "p_big": "#1", "p_line": top["short"],
            "p_detail": f"{int(top['points']):,} points", "p_bars": "", "p_trend": "",
            "p_path": ""}


def upset(ctx):
    best = None
    for event, c, winner, loser in ctx.results(7 * 24):
        w, l = ctx.rank(winner), ctx.rank(loser)
        if l <= 30 and w - l >= 15 and (not best or w - l > best[0]):
            best = (w - l, w, l, winner, loser, event, c)
    if not best:
        return None
    _, w, l, winner, loser, event, c = best
    short = tournament_info(event)[0]
    label, stage = SLAM_ABBREVIATIONS.get(short, short), round_short(round_name(c))
    return {"x_title": "UPSET", "x_big": f"#{w}" if w != UNRANKED else "#150+",
            "x_line": f"beat #{l}",
            "x_detail": fitting(f"{name_of(winner)} - {label} {stage}",
                                f"{name_of(winner)} - {stage}", name_of(winner)),
            "x_score": score_text(winner, loser)}


def upset_watch(ctx, current, upcoming):
    soon = ctx.now + timedelta(hours=24)
    watch = None
    for event in current + upcoming:
        for c in singles(event):
            players = c.get("competitors", [])
            if (ctx.state_of(c) != "pre" or len(players) != 2
                    or not all(p.get("athlete") for p in players)
                    or parse_time(c["date"]) > soon):
                continue
            a, b = sorted(players, key=ctx.rank)
            if ctx.rank(b) - ctx.rank(a) < 10:
                continue
            chance = win_probability(ctx.points(b), ctx.points(a))
            if not watch or chance > watch[0]:
                watch = (chance, a, b)
    if not watch:
        return None
    chance, a, b = watch
    return {"x_title": "UPSET WATCH", "x_big": f"{round(chance * 100)}%",
            "x_line": f"#{ctx.rank(b)} {name_of(b)}",
            "x_detail": f"vs #{ctx.rank(a)} {name_of(a)}"}


def sets_of(winner, loser):
    return [(int(a.get("value", 0)), int(b.get("value", 0)))
            for a, b in zip(winner.get("linescores", []), loser.get("linescores", []))]


def marathon(ctx):
    best = None
    for event, c, winner, loser in ctx.results(7 * 24):
        games = sum(a + b for a, b in sets_of(winner, loser))
        if games >= 36 and (not best or games > best[0]):
            best = (games, event, c, winner, loser)
    if not best:
        return None
    games, event, c, winner, loser = best
    return {"x_title": "MARATHON", "x_big": str(games),
            "x_line": f"games, {len(sets_of(winner, loser))} sets",
            "x_detail": f"{name_of(winner)} v {name_of(loser)}",
            "x_score": score_text(winner, loser)}


def bagels(ctx):
    count, by_player = 0, {}
    for _, _, winner, loser in ctx.results(7 * 24):
        for side, other in ((winner, loser), (loser, winner)):
            n = sum(1 for a, b in sets_of(side, other) if a == 6 and b == 0)
            count += n
            if n:
                by_player[name_of(side)] = by_player.get(name_of(side), 0) + n
    if count < 3:
        return None
    best = max(by_player.items(), key=lambda kv: kv[1])
    return {"x_title": "BAGELS", "x_big": str(count), "x_line": "6-0 sets",
            "x_detail": "in the last 7 days",
            "x_score": f"Most: {best[0]} ({best[1]})" if best[1] > 1 else ""}


def comeback(ctx):
    for event, c, winner, loser in sorted(ctx.results(7 * 24), key=lambda r: r[1]["date"],
                                          reverse=True):
        sets = sets_of(winner, loser)
        if len(sets) == 5 and all(a < b for a, b in sets[:2]):
            short = tournament_info(event)[0]
            label, stage = SLAM_ABBREVIATIONS.get(short, short), round_short(round_name(c))
            return {"x_title": "COMEBACK", "x_big": "0-2", "x_line": f"{name_of(winner)} won",
                    "x_detail": fitting(f"v {name_of(loser)} - {label} {stage}",
                                        f"v {name_of(loser)} - {stage}", f"v {name_of(loser)}"),
                    "x_score": score_text(winner, loser)}
    return None


def tiebreaks(ctx):
    won, played = {}, {}
    for _, _, winner, loser in ctx.results(7 * 24):
        for side, other in ((winner, loser), (loser, winner)):
            for a, b in sets_of(side, other):
                if {a, b} == {6, 7}:
                    played[name_of(side)] = played.get(name_of(side), 0) + 1
                    if a == 7:
                        won[name_of(side)] = won.get(name_of(side), 0) + 1
    if not won:
        return None
    name, count = max(won.items(), key=lambda kv: kv[1])
    if count < 3:
        return None
    return {"x_title": "TIEBREAKS", "x_big": str(count), "x_line": name,
            "x_detail": "won in last 7 days", "x_score": f"of {played[name]} played"}


def climber(ctx):
    climbers = [r for r in ctx.ranks.values()
                if r["rank"] <= 100 and r["previous"] and r["previous"] - r["rank"] >= 5]
    if not climbers:
        return None
    top = max(climbers, key=lambda r: r["previous"] - r["rank"])
    return {"x_title": "CLIMBER", "x_big": f"+{top['previous'] - top['rank']}",
            "x_line": top["short"], "x_detail": f"now #{top['rank']} - was #{top['previous']}"}


def leaders(ctx, count):
    return sorted(ctx.ranks.values(), key=lambda r: r["rank"])[:count]


def no1_lead(ctx):
    top = leaders(ctx, 2)
    if len(top) < 2:
        return None
    return {"x_title": "NO. 1 LEAD", "x_big": f"+{int(top[0]['points'] - top[1]['points'])}",
            "x_line": last_name(top[0]["short"]),
            "x_detail": f"points ahead of {last_name(top[1]['short'])}"}


def ladder(ctx, title):
    top = leaders(ctx, 4)
    if not top:
        return None
    return {"x_title": title, "x_big": "#1", "x_line": top[0]["short"],
            "x_detail": f"{int(top[0]['points']):,} points",
            "x_ladder": ",".join(f"{last_name(r['short'])}:{int(r['points'])}" for r in top)}


def extra_tile(ctx, current, upcoming, season_break):
    tile = upset(ctx) or upset_watch(ctx, current, upcoming)
    if not tile and season_break:
        tile = ladder(ctx, "YEAR-END TOP 4" if ctx.now.month >= 11 else "TOP 4")
    if not tile:
        # A different fact each day.
        options = [f for f in (marathon(ctx), bagels(ctx), comeback(ctx), tiebreaks(ctx),
                               climber(ctx), no1_lead(ctx), ladder(ctx, "TOP 4")) if f]
        tile = options[ctx.now.timetuple().tm_yday % len(options)] if options else None
    full = {"x_title": "", "x_big": "", "x_line": "", "x_detail": "", "x_score": "",
            "x_ladder": ""}
    full.update(tile or {"x_title": "RANKINGS", "x_big": "--"})
    return full


def strip(ctx, season):
    """Markers and winners of the Grand Slams and Finals of `season`."""
    kept = ctx.state if ctx.state is not None else {}
    markers = dict(DEFAULT_MARKERS)
    markers.update(kept.setdefault("markers", {}).get(str(season), {}))
    winners = kept.setdefault("winners", {}).setdefault(str(season), {})

    def learn(event):
        label = SLAM_ABBREVIATIONS.get(tournament_info(event)[0])
        if not label or start_date(event).year != season:
            return
        first = main_start_date(event)
        if first.year == season:
            markers[label] = first.timetuple().tm_yday
            kept["markers"].setdefault(str(season), {})[label] = markers[label]
        winner = ctx.final_winner(event)
        if winner:
            winners[label] = tag_of(name_of(winner))

    for event in ctx.events:
        learn(event)
    # Champions of earlier events, fetched once each (retried daily).
    today = ctx.now.date()
    tries = kept.setdefault("tries", {})
    for label, day in markers.items():
        first = date(season, 1, 1) + timedelta(days=day - 1)
        key = f"{season}-{label}"
        if label in winners or first + timedelta(days=16) >= today or tries.get(key) == str(today):
            continue
        tries[key] = str(today)
        window = f"{first - timedelta(days=10):%Y%m%d}-{first + timedelta(days=16):%Y%m%d}"
        try:
            for event in get(f"scoreboard?dates={window}").get("events", []):
                learn(event)
        except (OSError, ValueError) as error:
            print(f"winners {label}: {error}", file=sys.stderr)
    return {"segments": SEGMENTS,
            "markers": ",".join(f"{k}:{v}" for k, v in markers.items()),
            "winners": ",".join(f"{k}:{winners[k]}" for k in markers if winners.get(k))}


def next_slam(ctx, lead, current):
    """(name, days until its main draw) of the next Grand Slam, unless it is
    already the tournament in tile 1."""
    events = [e for e in ctx.events if tournament_info(e)[1] == "Grand Slam"]
    if any(e in current or e is lead for e in events):
        return None
    today = ctx.now.date()
    upcoming = sorted((main_start_date(e), tournament_info(e)[0]) for e in events
                      if main_start_date(e) > today)
    if upcoming:
        return upcoming[0][1], (upcoming[0][0] - today).days
    kept = (ctx.state or {}).get("markers", {})
    for year in (today.year, today.year + 1):
        days = dict(DEFAULT_MARKERS)
        days.update(kept.get(str(year), {}))
        for label in ("AO", "RG", "WIM", "USO"):
            first = date(year, 1, 1) + timedelta(days=days[label] - 1)
            if first > today:
                return SLAM_NAMES[label], (first - today).days
    return None


def notes(ctx, lead, current, season):
    """Candidates for the bottom line."""
    found = []
    key = (ctx.now.month, ctx.now.day)
    for year, text in ON_THIS_DAY.get(key, []):
        found.append(f"{ctx.now:%b} {ctx.now.day}, {year}: {text}")
    top100 = {last_name(r["short"]) for r in ctx.ranks.values() if r["rank"] <= 100}
    for name, year in BIRTHDAYS.get(key, []):
        if name in LEGENDS or name in top100:
            found.append(f"Happy birthday, {name}: {ctx.now.year - year} today")
    results = list(ctx.results(24))
    if results:
        def notability(r):
            event, c, winner, loser = r
            stage = {"Final": 0, "Semifinal": 1}.get(round_name(c), 2)
            return stage, -PRIORITY.get(tournament_info(event)[1], 0), min(
                ctx.rank(winner), ctx.rank(loser))
        event, c, winner, loser = min(results, key=notability)
        result = f"{name_of(winner)} beat {name_of(loser)} {score_text(winner, loser)}"
        prefix = f"{tournament_info(event)[0]} {round_short(round_name(c))}: "
        found.append(prefix + result if len(prefix + result) <= NOTE_LIMIT else result)
    slam = next_slam(ctx, lead, current)
    if slam:
        name, days = slam
        found.append(f"{name} starts {'tomorrow' if days == 1 else f'in {days} days'}")
    if ctx.state is not None:
        decided = [p for p in ctx.state.get("picks", {}).values()
                   if p.get("winner") and p.get("season") == season]
        if decided:
            hits = sum(1 for p in decided if p["winner"] == p["pick"])
            found.append(f"Model picks: {hits} of {len(decided)} titles right in {season}")
    return [ascii_text(n, NOTE_LIMIT) for n in found]


def update_picks(ctx):
    """Records the winners of tournaments the model picked."""
    if ctx.state is None:
        return
    picks = ctx.state.setdefault("picks", {})
    for event in ctx.events:
        entry = picks.get(str(event.get("id")))
        if entry and not entry.get("winner"):
            winner = ctx.final_winner(event)
            if winner:
                entry["winner"] = athlete_key(winner)
    # Forget picks of tournaments two seasons old.
    for key in [k for k, p in picks.items() if p.get("season", 0) < ctx.now.year - 1]:
        del picks[key]


def build(now, favourites, seed=None, replay=False, state=None):
    rankings = get("rankings")["rankings"][0]["ranks"]
    ranks = {}
    for entry in rankings:
        athlete = entry["athlete"]
        ranks[athlete["id"]] = {
            "rank": int(entry["current"]), "previous": int(entry.get("previous") or 0),
            "points": float(entry.get("points") or 0),
            "short": ascii_text(athlete.get("shortname") or athlete.get("displayName", "")),
        }
    window = f"{(now - timedelta(days=10)):%Y%m%d}-{(now + timedelta(days=60)):%Y%m%d}"
    events = get(f"scoreboard?dates={window}").get("events", [])
    news = get("news").get("articles", [])
    ctx = Context(now, replay, ranks, events, state, favourites, seed)

    articles = sorted((a for a in news if a.get("headline")),
                      key=lambda a: a.get("published", ""), reverse=True)

    def priority(event):
        return PRIORITY.get(tournament_info(event)[1], 0)

    current = [e for e in events
               if parse_time(e["date"]) <= now <= parse_time(e["endDate"]) and singles(e)]
    upcoming = sorted((e for e in events if parse_time(e["date"]) > now),
                      key=lambda e: (start_date(e), -priority(e)))
    current.sort(key=priority, reverse=True)
    lead = current[0] if current else (upcoming[0] if upcoming else None)
    season_break = off_season(now, current, events)
    # The strip shows the season just ended until the next one starts.
    season = now.year - 1 if season_break and now.month == 1 else now.year

    digest = {"v": 1, "generated": int(now.timestamp()), "year": season,
              "story": ascii_text(articles[0]["headline"], 90) if articles else "No ATP news"}
    update_picks(ctx)
    digest.update(event_tile(ctx, lead, current, upcoming, season_break))
    digest.update(pick_tile(ctx, lead, current, upcoming))
    digest.update(extra_tile(ctx, current, upcoming, season_break))
    digest.update(strip(ctx, season))
    found = notes(ctx, lead, current, season)
    digest["note"] = found[now.hour % len(found)] if found else ""
    return digest


def load_state(path):
    try:
        with open(path, encoding="utf-8") as f:
            state = json.load(f)
        return state if isinstance(state, dict) else {}
    except (OSError, ValueError):
        return {}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="site/tennis.json")
    parser.add_argument("--state", default=None,
                        help="JSON file kept between runs (read, then rewritten)")
    parser.add_argument("--seed", type=int, default=None, help="random seed for tests")
    parser.add_argument("--now", default=None,
                        help="pretend time, e.g. 2026-01-20T03:00Z, to replay a past week")
    args = parser.parse_args()
    favourites = {name.strip().lower() for name in
                  os.environ.get("TENNIS_FAVOURITES", "").split(",") if name.strip()}
    now = (parse_time(args.now) if args.now else
           datetime.now(timezone.utc).replace(second=0, microsecond=0))
    state = load_state(args.state) if args.state else None
    digest = build(now, favourites, args.seed, replay=bool(args.now), state=state)
    text = json.dumps(digest, ensure_ascii=True, separators=(",", ":"))
    if len(text) > 4096:
        sys.exit(f"digest too large: {len(text)} bytes")
    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
    with open(args.output, "w", encoding="ascii") as f:
        f.write(text)
    if args.state:
        with open(args.state, "w", encoding="utf-8") as f:
            json.dump(state, f, separators=(",", ":"))
    print(json.dumps(digest, indent=1))


if __name__ == "__main__":
    main()
