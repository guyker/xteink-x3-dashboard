"""Build tennis.json, the ATP digest shown on the X3 Sport dashboard.

Reads ESPN's public (undocumented) ATP endpoints and writes one small, flat,
ASCII-only JSON object that the firmware parses (see src/sport.h):

  story        editorial heading for the strongest available signal
  e_*          tile 1: the strongest near-term upset threat (e_edge: match
               win chance), opponent, time and context, or the next event
  p_*          tile 2: the title forecast, biggest daily swing (p_change),
               path to the title, late-round draw and champion verdict
  x_*          tile 3: field changes, Race/points stakes, qualifiers, upsets,
               surface results and unusual fresh records, then season context
  segments     surface season strip, days of the year
  markers      Grand Slams and the ATP Finals on the strip
  winners      their champions this season, as 3-letter tags
  note         bottom line: model or match-history context

Title chances are model estimates, not betting odds. The model blends overall
and surface Elo from recent ATP results and adjusts men's Slam matches for
best-of-five. It projects a seeded Slam field until the draw is known, then
uses published matchups and completed results. ATP Finals are simulated as
two round-robin groups and semi-finals until the knockout lineup is known.

The trend, the model's record, the season's winners and the match history
(streaks, surface records, head-to-heads and Race points, from ESPN's results
since 1 January of last year) need earlier runs: --state reads and rewrites a
JSON file, which the workflow keeps on GitHub Pages next to tennis.json. Its
first run fetches the history once. Without it these use only the last ten
days (the winners are then fetched again from ESPN). Race and defended points
are estimated from the ATP points table and the rounds reached, not official.
Material venue weather comes from Open-Meteo (not in replays).

The keys and their size limits are listed at the top of src/sport.h; change
both together.

Usage: python tools/tennis_digest.py --output site/tennis.json --state site/state.json
Optional favourite players (last names, comma separated) break matchup ties:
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
import urllib.error
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from datetime import date, datetime, timedelta, timezone
from functools import cached_property

import tennis_pick

BASE = "https://site.api.espn.com/apis/site/v2/sports/tennis/atp"
CORE = "https://sports.core.api.espn.com/v2/sports/tennis"
GEOCODE = "https://geocoding-api.open-meteo.com/v1/search"
FORECAST = "https://api.open-meteo.com/v1/forecast"
FORECAST_KEEP = 24 * 3600  # Seconds a kept forecast stands in for a failed one.
EXPONENT = 0.9
PICK_MODEL = 2
# Official pre-draw absences are scoped to one edition, never inferred from news.
PICK_ABSENCES = {
    # https://ausopen.com/articles/news/australian-open-2027-entry-lists-revealed
    "154-2027": ("2026-12-09", {"3623"}),  # Sinner
}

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
    ("Dallas", ("Dallas", "ATP 500", "indoor")),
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
LINE_CHARS = 19      # About the characters of a tile line at 12 pt.
TREND_FROM = 2       # Smallest change in a title chance shown, percentage points.
LABEL_CHARS = 15     # Names in the device's lists (sport.h LABEL - 1).
# Ranking points by the furthest round reached (2025 tables; 32-draw first
# rounds earn nothing). Other events, such as team cups, are not counted.
POINTS = {
    "Grand Slam": {"W": 2000, "F": 1300, "SF": 800, "QF": 400, "R16": 200, "R32": 100,
                   "R64": 50, "R128": 10},
    "Masters 1000": {"W": 1000, "F": 650, "SF": 400, "QF": 200, "R16": 100, "R32": 50,
                     "R64": 30, "R128": 10},
    "ATP 500": {"W": 500, "F": 330, "SF": 200, "QF": 100, "R16": 50},
    "ATP 250": {"W": 250, "F": 165, "SF": 100, "QF": 50, "R16": 25},
}
NOT_COUNTED = re.compile(r"\bCup\b|Laver|Davis|Next Gen|Six Kings|Exhibition", re.I)
RACE_FROM_MONTH = 9  # The Race to the ATP Finals is shown from September.
FINALS_PLACES = 8

def fetch(url, attempts=3):
    request = urllib.request.Request(url, headers={"User-Agent": "xteink-x3-dashboard"})
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                return json.load(response)
        except (OSError, ValueError) as error:  # URLError, timeouts, bad JSON.
            if attempt == attempts - 1:
                raise
            print(f"{url}: {error}; retrying", file=sys.stderr)
            time.sleep(10 * (attempt + 1))


def get(path, attempts=3):
    return fetch(f"{BASE}/{path}", attempts)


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
    # Matches without a date (not yet scheduled) are left out: every user
    # orders or compares them by date.
    for grouping in event.get("groupings", []):
        if grouping.get("grouping", {}).get("slug") == "mens-singles":
            return [c for c in grouping.get("competitions", []) if c.get("date")
                    and "qualif" not in c.get("round", {}).get("displayName", "").lower()]
    return []


def qualifying(event):
    for grouping in event.get("groupings", []):
        if grouping.get("grouping", {}).get("slug") == "mens-singles":
            return [c for c in grouping.get("competitions", []) if c.get("date")
                    and "qualif" in c.get("round", {}).get("displayName", "").lower()]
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


ORDINAL_ROUNDS = {"First": 1, "Second": 2, "Third": 3, "Fourth": 4}
SCORE_CHARS = 15  # Device e_score buffer (SHORT = 16) less its terminator.


def round_short(name):
    table = {"Quarterfinal": "QF", "Quarterfinals": "QF", "Semifinal": "SF",
             "Semifinals": "SF", "Final": "F", "Group Stage": "Group"}
    if name in table:
        return table[name]
    ordinal = re.fullmatch(r"(\w+) Round", name)
    if ordinal and ordinal.group(1) in ORDINAL_ROUNDS:
        return f"R{ORDINAL_ROUNDS[ordinal.group(1)]}"
    return re.sub(r"Round (?:of )?(\d+)", r"R\1", name)


def score_text(first, second, limit=SCORE_CHARS):
    """Set scores from `first`'s side, e.g. '7-6(5) 3-6 6-4'. Too long for
    the device, tiebreak points go first, then the oldest sets, so the
    current set always shows."""
    sets, plain = [], []
    for a, b in zip(first.get("linescores", []), second.get("linescores", [])):
        x, y = int(a.get("value", 0)), int(b.get("value", 0))
        text = f"{x}-{y}"
        plain.append(text)
        if "tiebreak" in a and "tiebreak" in b and {x, y} == {6, 7}:
            text += f"({min(int(a['tiebreak']), int(b['tiebreak']))})"
        sets.append(text)
    for candidate in (sets, plain):
        if len(" ".join(candidate)) <= limit:
            return " ".join(candidate)
    while len(plain) > 1 and len(" ".join(plain)) > limit:
        plain = plain[1:]
    return " ".join(plain)[:limit]


def win_probability(points_a, points_b):
    return 1 / (1 + (points_b / points_a) ** EXPONENT)


def simulate_finals(seeds, chance, rng):
    """The ATP Finals: two round-robin groups of four (seeds 1 and 2 apart,
    then 3-4, 5-6 and 7-8 drawn one into each group); the top two of each
    group play crossed semi-finals. Ties on wins are drawn at random."""
    def play(a, b):
        return a if rng.random() < chance(a, b) else b

    wins = dict.fromkeys(seeds, 0)
    for _ in range(tennis_pick.SIMULATIONS):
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
                    record[play(group[i], group[j])] += 1
            ranked = sorted(group, key=lambda p: (-record[p], rng.random()))
            qualifiers.append(ranked[:2])
        (a1, a2), (b1, b2) = qualifiers
        champion = play(play(a1, b2), play(b1, a2))
        wins[champion] += 1
    return {key: count / tennis_pick.SIMULATIONS for key, count in wins.items()}


class Context:
    """What every tile needs: the time, rankings, events and kept state."""

    def __init__(self, now, replay, ranks, events, state, favourites, seed):
        self.now, self.replay, self.ranks, self.events = now, replay, ranks, events
        self.state, self.favourites, self.seed = state, favourites, seed
        # Match history kept between runs (or for this run only).
        self.log = state.setdefault("log", {}) if state is not None else {}
        positive = [r["points"] for r in ranks.values() if r["points"] > 0]
        self.floor_points = min(positive, default=2.0) / 2

    def points(self, competitor):
        entry = self.ranks.get(athlete_key(competitor))
        return entry["points"] if entry and entry["points"] > 0 else self.floor_points

    def rank(self, competitor):
        return rank_of(competitor, self.ranks)

    @cached_property
    def pick_ratings(self):
        now, window = self.now.timestamp(), tennis_pick.HISTORY_DAYS * 86400
        history = (m for m in self.log.get("pick_matches", {}).values()
                   if now - window <= m[0] <= now) if self.log.get("pick_since") else ()
        return tennis_pick.Ratings(history)

    def pick_chance(self, event, competitors):
        _, category, surface = tournament_info(event)
        points = {k: r["points"] for k, r in self.ranks.items() if r["points"] > 0}
        points.update((athlete_key(p), self.points(p)) for p in competitors)
        return tennis_pick.match_probability(self.pick_ratings.strengths(points, surface),
                                             category == "Grand Slam")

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


def off_season(now, current, events):
    """Between the season's end (no tournament running from 20 November) and
    the first tournament of January."""
    if current:
        return False
    if now.month == 12 or (now.month == 11 and now.day >= 20):
        return True
    return now.month == 1 and not any(
        parse_time(e["date"]).year == now.year and parse_time(e["date"]) <= now for e in events)


def match_to_watch(ctx, events):
    """The strongest model-backed upset threat among named matches in 24 hours."""
    deadline = ctx.now + timedelta(hours=24)
    best = None
    for event in events:
        candidates = []
        for c in singles(event):
            when = parse_time(c["date"])
            players = draw_players(c)
            if len(players) != 2 or not ctx.now <= when <= deadline or ctx.state_of(c) != "pre":
                continue
            a, b = sorted(players, key=ctx.rank)
            if ctx.rank(a) > 50 or ctx.rank(b) - ctx.rank(a) < 5 or ctx.rank(b) == UNRANKED:
                continue
            candidates.append((c, a, b))
        if not candidates:
            continue
        chance = ctx.pick_chance(event, (p for _, a, b in candidates for p in (a, b)))
        for c, a, b in candidates:
            probability = round(100 * chance(athlete_key(b), athlete_key(a)))
            if probability < 30:
                continue
            score = (probability, PRIORITY.get(tournament_info(event)[1], 0),
                     any(name_of(p).lower() in ctx.favourites for p in (a, b)),
                     -ctx.rank(a), -started(c))
            if best is None or score > best[0]:
                best = (score, event, c, a, b)
    return best[1:] + (best[0][0],) if best else None


def event_tile(ctx, lead, watch):
    """Tile 1: why to watch a match; otherwise time and surface context."""
    tile = {"e_title": "ON THE RADAR", "e_name": "Schedule pending",
            "e_sub": "No matchup rated", "e_start": "", "e_surface": ""}
    if watch:
        lead, featured, favourite, underdog, probability = watch
    if not lead:
        return tile
    short, _, surface = tournament_info(lead)
    first_day = main_start_date(lead)
    tile.update(e_name=ascii_text(short, 27), e_surface=surface, e_start=first_day.isoformat())
    if watch:
        rank_only = round(100 * win_probability(ctx.points(underdog), ctx.points(favourite)))
        gap = probability - rank_only
        reason = f"{gap:+d}pt vs rank model" if gap >= 5 else f"vs world #{ctx.rank(favourite)}"
        tile.update(e_title="MATCH WATCH", e_sub=f"#{ctx.rank(underdog)} to win",
                    e_match=ascii_text(f"{name_of(underdog)} v {name_of(favourite)}", 39),
                    e_edge=probability, e_match_utc=started(featured),
                    e_round=round_short(round_name(featured)), e_more=reason,
                    e_h2h=head_to_head(ctx, underdog, favourite))
        if parse_time(featured["date"]).date() == ctx.now.date():
            weather = venue_weather(ctx, lead, True)
            if weather and (weather[0] >= 33 or (weather[1] or 0) >= 40):
                tile["e_temp"] = weather[0]
                if (weather[1] or 0) >= 40:
                    tile["e_rain"] = weather[1]
    return tile


def rounds_of(event):
    """Main-draw round names in playing order."""
    first = {}
    for c in singles(event):
        first.setdefault(round_name(c), c["date"])
        first[round_name(c)] = min(first[round_name(c)], c["date"])
    return sorted(first, key=first.get)


# --- Match history ---------------------------------------------------------------

def decided(ctx, c):
    """(winner, loser) of a completed singles match, else None."""
    players = c.get("competitors", [])
    if len(players) != 2 or not all(p.get("athlete") for p in players) or not ctx.done(c):
        return None
    winner = next((p for p in players if p.get("winner")), None)
    loser = next((p for p in players if p.get("winner") is False), None)
    return (winner, loser) if winner and loser else None


def counted(event):
    return tournament_info(event)[1] != "Exhibition" and not NOT_COUNTED.search(
        event.get("name", ""))


def stages(ctx, event):
    """Furthest stage reached by each player of a knockout draw: 'W', 'F', 'SF',
    'QF', 'R16', 'R32'... A player counts in a round once drawn in it."""
    rounds = rounds_of(event)
    if "Final" not in rounds or "Quarterfinal" not in rounds:
        return {}
    qf = rounds.index("Quarterfinal")
    reached = {}
    for c in singles(event):
        name = round_name(c)
        if name not in rounds or (ctx.replay and parse_time(c["date"]) > ctx.now):
            continue
        for p in c.get("competitors", []):
            if not p.get("athlete"):
                continue
            title = name == "Final" and ctx.done(c) and p.get("winner")
            index = len(rounds) if title else rounds.index(name)
            reached[athlete_key(p)] = max(reached.get(athlete_key(p), -1), index)
    labels = {qf: "QF", qf + 1: "SF", qf + 2: "F", len(rounds): "W"}
    return {key: labels.get(i) or f"R{2 ** (qf - i + 3)}" for key, i in reached.items()}


def points_of(ctx, event):
    """Ranking points earned so far in a tournament: key -> (points, stage)."""
    if not counted(event):
        return {}
    category = tournament_info(event)[1]
    if category == "Finals":  # 200 a group win, 400 for the semi-final, 500 the final.
        result = {}
        for c in singles(event):
            pair = decided(ctx, c)
            if not pair:
                continue
            name = round_name(c)
            key = athlete_key(pair[0])
            gain, stage = ((500, "W") if name == "Final" else (400, "F") if name == "Semifinal"
                           else (200, "RR"))
            points, best = result.get(key, (0, "RR"))
            result[key] = (points + gain, stage if gain > 200 else best)
        return result
    table = POINTS.get(category, POINTS["ATP 250"])
    return {key: (table[stage], stage) for key, stage in stages(ctx, event).items()
            if table.get(stage)}


def absorb(ctx, events):
    """Adds new completed matches to the history: winning streaks, surface
    records, head-to-heads and last results; and each tournament's points."""
    log = ctx.log
    seen = log.setdefault("seen", {})
    matches = []
    for event in events:
        season = str(main_start_date(event).year)
        points = points_of(ctx, event)
        if points:
            log.setdefault("race", {}).setdefault(season, {})[str(event["id"])] = {
                key: value for key, (value, _) in points.items()}
            names = log.setdefault("names", {})
            for c in singles(event):
                for p in c.get("competitors", []):
                    if p.get("athlete") and athlete_key(p) in points:
                        names[athlete_key(p)] = name_of(p)[:LABEL_CHARS]
        for c in singles(event):
            pair = decided(ctx, c)
            if pair and str(c.get("id")) not in seen:
                matches.append((c["date"], event, c) + pair)
    for when, event, c, winner, loser in sorted(matches, key=lambda m: m[0]):
        seen[str(c.get("id"))] = when[:10]
        at = int(parse_time(when).timestamp())
        w, l = athlete_key(winner), athlete_key(loser)
        streaks = log.setdefault("streak", {})
        streaks[w] = [streaks.get(w, [0, 0])[0] + 1, at]
        streaks[l] = [0, at]
        surface = tournament_info(event)[2]
        records = log.setdefault("surface", {}).setdefault(when[:4], {})
        for key, won in ((w, True), (l, False)):
            records.setdefault(key, {}).setdefault(surface, [0, 0])[0 if won else 1] += 1
        first, second = sorted((w, l))
        pair = log.setdefault("h2h", {}).setdefault(f"{first}|{second}", [0, 0, 0])
        pair[0 if w == first else 1] += 1
        pair[2] = int(when[:4])
        short = tournament_info(event)[0]
        where = f"{SLAM_ABBREVIATIONS.get(short, short)} {round_short(round_name(c))}"
        for key, other, won in ((w, loser, True), (l, winner, False)):
            if key in ctx.ranks:
                log.setdefault("last", {})[key] = {
                    "at": at, "won": won, "opp": name_of(other), "where": where,
                    "score": score_text(winner, loser) if won else score_text(loser, winner)}


def absorb_pick_matches(ctx, events, history):
    cutoff = (ctx.now - timedelta(days=tennis_pick.HISTORY_DAYS)).timestamp()
    for event in events:
        if not counted(event):
            continue
        _, category, surface = tournament_info(event)
        for c in singles(event):
            if c["status"]["type"].get("name") != "STATUS_FINAL":
                continue
            when = parse_time(c["date"])
            if when > ctx.now or when.timestamp() < cutoff:
                continue
            pair = decided(ctx, c)
            if pair and c.get("id") and len(draw_players(c)) == 2:
                winner, loser = map(athlete_key, pair)
                history[c["id"]] = [int(when.timestamp()), winner, loser,
                                    surface, category == "Grand Slam"]


def historical_events(start, end):
    found = {}
    while start <= end:
        stop = min(start + timedelta(days=59), end)
        for event in get(f"scoreboard?dates={start:%Y%m%d}-{stop:%Y%m%d}").get("events", []):
            found[event.get("id")] = event
        start = stop + timedelta(days=1)
    return list(found.values())


def bootstrap(ctx):
    """Absorbs the results since 1 January of last year, once, so that the
    history starts complete. All or nothing: a failure retries next run."""
    if ctx.log.get("since") and ctx.log.get("pick_since") and not ctx.replay:
        return
    start = date(ctx.now.year - 1, 1, 1)
    pick_start = (ctx.now - timedelta(days=tennis_pick.HISTORY_DAYS)).date()
    try:
        events = historical_events(min(start, pick_start),
                                   (ctx.now - timedelta(days=10)).date())
    except (OSError, ValueError) as error:
        print(f"history: {error}", file=sys.stderr)
        return
    if ctx.state is not None and not ctx.log.get("since"):
        absorb(ctx, [e for e in events if main_start_date(e) >= start])
        ctx.log["since"] = start.isoformat()
    absorb_pick_matches(ctx, events, ctx.log.setdefault("pick_matches", {}))
    ctx.log["pick_since"] = pick_start.isoformat()


def prune(ctx):
    """Keeps the history bounded."""
    log, now = ctx.log, ctx.now.timestamp()
    cutoff = (ctx.now - timedelta(days=30)).date().isoformat()
    log["seen"] = {k: d for k, d in log.get("seen", {}).items() if d >= cutoff}
    pick_cutoff = now - tennis_pick.HISTORY_DAYS * 86400
    log["pick_matches"] = {k: m for k, m in log.get("pick_matches", {}).items()
                          if m[0] >= pick_cutoff}
    for name in ("race", "surface"):
        log[name] = {y: v for y, v in log.get(name, {}).items() if int(y) >= ctx.now.year - 1}
    log["h2h"] = {k: v for k, v in log.get("h2h", {}).items() if v[2] >= ctx.now.year - 2}
    log["streak"] = {k: v for k, v in log.get("streak", {}).items()
                     if v[0] and now - v[1] < 60 * 86400}
    log["last"] = {k: v for k, v in log.get("last", {}).items() if now - v["at"] < 120 * 86400}
    race_keys = {k for season in log.get("race", {}).values() for e in season.values() for k in e}
    log["names"] = {k: v for k, v in log.get("names", {}).items() if k in race_keys}
    if ctx.state is not None:
        ctx.state["forecasts"] = {k: v for k, v in ctx.state.get("forecasts", {}).items()
                                  if now - v["at"] <= FORECAST_KEEP}


def head_to_head(ctx, a, b):
    """'3-1' from `a`'s side, from the kept history; '' without a meeting."""
    first, second = sorted((athlete_key(a), athlete_key(b)))
    record = ctx.log.get("h2h", {}).get(f"{first}|{second}")
    if not record or record[0] + record[1] == 0:
        return ""
    mine, theirs = record[:2] if athlete_key(a) == first else record[1::-1]
    return f"{mine}-{theirs}"


def race(ctx, season):
    """Estimated Race points of `season`, best first: [(key, points)]."""
    total = {}
    for points in ctx.log.get("race", {}).get(str(season), {}).values():
        for key, value in points.items():
            total[key] = total.get(key, 0) + value
    return sorted(total.items(), key=lambda kv: -kv[1])


def player_name(ctx, key):
    entry = ctx.ranks.get(key)
    return last_name(entry["short"]) if entry else ctx.log.get("names", {}).get(key, "")


def venue_weather(ctx, event, ongoing):
    """(highest temperature, rain chance or None) at an outdoor venue today, or
    on the first day of an upcoming tournament; None if unknown."""
    if ctx.replay or tournament_info(event)[2] == "indoor":
        return None
    if not ongoing and main_start_date(event) > (ctx.now + timedelta(days=14)).date():
        return None
    venue = ascii_text((event.get("venue") or {}).get("displayName", ""))
    if not venue:
        return None
    places = ctx.state.setdefault("places", {}) if ctx.state is not None else {}
    # The last good forecast per venue, used for a day when Open-Meteo refuses
    # requests from GitHub's shared runners (HTTP 429).
    kept = ctx.state.setdefault("forecasts", {}) if ctx.state is not None else {}
    try:
        if venue not in places:
            city, _, country = venue.partition(", ")
            results = fetch(f"{GEOCODE}?name={urllib.parse.quote(city)}&count=10").get(
                "results") or []
            match = next((r for r in results if r.get("country") == country), None)
            match = match or (results[0] if results else None)
            if not match:
                return None
            places[venue] = [round(match["latitude"], 3), round(match["longitude"], 3)]
        latitude, longitude = places[venue]
        forecast = fetch(f"{FORECAST}?latitude={latitude}&longitude={longitude}"
                         "&daily=temperature_2m_max,precipitation_probability_max"
                         "&timezone=auto&forecast_days=16")
        kept[venue] = {"at": int(ctx.now.timestamp()),
                       "utc_offset_seconds": forecast.get("utc_offset_seconds", 0),
                       "daily": forecast.get("daily", {})}
    except (OSError, ValueError, KeyError) as error:
        print(f"weather {venue}: {error}", file=sys.stderr)
        forecast = kept.get(venue)
        if not forecast or ctx.now.timestamp() - forecast["at"] > FORECAST_KEEP:
            return None
    local = ctx.now + timedelta(seconds=forecast.get("utc_offset_seconds", 0))
    day = (local.date() if ongoing else main_start_date(event)).isoformat()
    daily = forecast.get("daily", {})
    if day not in daily.get("time", []):
        return None
    i = daily["time"].index(day)
    temperature = daily.get("temperature_2m_max", [None])[i]
    rain = daily.get("precipitation_probability_max", [None])[i]
    if temperature is None:
        return None
    return round(temperature), None if rain is None else round(rain)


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


def trend_text(ctx, target, chances, names, projected, lost):
    """Track the biggest comparable daily change and its verified context."""
    if ctx.state is None:
        return "", ""
    today = ctx.now.date().isoformat()
    odds = ctx.state.get("odds") or {}
    if odds.get("target") != target.get("id") or odds.get("model") != PICK_MODEL:
        odds = {"target": target.get("id"), "model": PICK_MODEL,
                "day": today, "chances": {}, "previous": {}}
    if odds.get("day") != today:
        odds["previous"], odds["day"] = odds.get("chances", {}), today
        odds["previous_projected"] = odds.get("projected", False)
    odds["chances"] = {key: round(chance * 100) for key, chance in chances[:16]}
    odds["projected"] = projected
    ctx.state["odds"] = odds
    before = odds.get("previous", {})
    changes = [(k, (0 if k in lost else odds["chances"][k]) - old)
               for k, old in before.items() if k in odds["chances"] or k in lost]
    key, move = max(changes, key=lambda row: abs(row[1]), default=("", 0))
    leader = chances[0][0]
    change = odds["chances"][leader] - before.get(leader, odds["chances"][leader])
    trend = f"{change:+d}" if abs(change) >= TREND_FROM else ""
    confirmed = bool(before and odds.get("previous_projected") and not projected)
    if abs(move) >= 3:
        context = " OUT" if key in lost else " Draw set" if confirmed else ""
        return trend, ascii_text(f"{last_name(names[key])} {move:+d}pt{context}", 39)
    return trend, "Draw confirmed" if confirmed else ""


def record_pick(ctx, target, label, chances, name, ongoing):
    """Keeps the favourite and the field's chances before each tournament
    starts (or on its first day) so the winner can be compared later."""
    if ctx.state is None:
        return
    picks = ctx.state.setdefault("picks", {})
    key = str(target.get("id"))
    if not ongoing or key not in picks:
        picks[key] = {"label": label, "season": main_start_date(target).year,
                      "pick": chances[0][0], "name": name, "winner": None,
                      "chance": round(chances[0][1] * 100),
                      "odds": {k: round(c * 100) for k, c in chances[:32]},
                      "ends": target.get("endDate", "")}


def model_verdict(ctx, target, champion):
    """How the model's pick did, e.g. 'Model's pick, 37%' or 'Picked Zverev
    37%, him 15%'; '' without a recorded pick."""
    entry = (ctx.state or {}).get("picks", {}).get(str(target.get("id")))
    if not entry or not entry.get("pick"):
        return ""
    if entry["pick"] == athlete_key(champion):
        return f"Model's pick, {entry.get('chance', 0)}%"
    odds = entry.get("odds", {})
    chance = odds.get(athlete_key(champion))
    if chance is None:
        chance = f"<{max(1, min(odds.values(), default=1))}"
    pick, picked = entry.get("name", ""), entry.get("chance", 0)
    return fitting(f"Picked {pick} {picked}%, him {chance}%",
                   f"Pick {pick} {picked}%, him {chance}%", f"Model had him {chance}%")


def finals_started(ctx):
    return any(tournament_info(e)[1] == "Finals" and start_date(e).year == ctx.now.year
               and parse_time(e["date"]) <= ctx.now for e in ctx.events)


def race_story(ctx, current):
    """The estimated Race to the ATP Finals around the qualifying cut."""
    if (ctx.state is None or not ctx.log.get("since") or ctx.now.month < RACE_FROM_MONTH
            or off_season(ctx.now, current, ctx.events) or finals_started(ctx)):
        return None
    standings = [(k, p) for k, p in race(ctx, ctx.now.year) if player_name(ctx, k)]
    if len(standings) < FINALS_PLACES + 1:
        return None
    (eighth, points8), (ninth, points9) = standings[FINALS_PLACES - 1:FINALS_PLACES + 1]
    name9 = player_name(ctx, ninth)
    gap = points8 - points9
    return {"x_title": "RACE TO FINALS", "x_big": f"#{FINALS_PLACES}",
            "x_line": player_name(ctx, eighth), "x_detail": f"{points8:,} Race points",
            "x_score": (fitting(f"{name9} level with 8th", "9th level with 8th") if not gap else
                        fitting(f"{name9} {gap:,} behind", f"9th is {gap:,} behind"))}


def draw_players(c):
    return [p for p in c.get("competitors", [])
            if p.get("athlete") and re.fullmatch(r"[1-9]\d*", str(athlete_key(p) or ""))]


def group_match(c):
    name = round_name(c).lower()
    return "robin" in name or "group" in name


def opening_round(matches, alive):
    """Fix the first simulated pairings when ESPN supplies the active round."""
    rounds = {}
    for c in matches:
        if not group_match(c):
            rounds.setdefault(round_name(c), []).append(c)
    for stage in sorted(rounds.values(), key=lambda ms: min(c["date"] for c in ms),
                        reverse=True):
        slots, covered = [], set()
        for c in sorted(stage, key=lambda c: c["id"]):
            players = draw_players(c)
            if len(players) != 2:
                break
            keys = tuple(k for k in map(athlete_key, players) if k in alive)
            if keys:
                if covered.intersection(keys):
                    break
                covered.update(keys)
                slots.append(keys)
        else:
            if covered == alive and any(len(slot) == 2 for slot in slots):
                return slots
    return None


def draw_of(ctx, matches, chance):
    """From the quarter-finals, the latest round with all its players known:
    (title, 'Name:chance,...') in pairs; 100 and 0 once a match is decided."""
    for name, size, title in (("Final", 1, "FINAL"), ("Semifinal", 2, "SEMIFINALS"),
                              ("Quarterfinal", 4, "QUARTERFINALS")):
        stage = [c for c in matches if round_name(c) == name]
        if len(stage) != size or any(len(draw_players(c)) != 2 for c in stage):
            continue
        entries = []
        for c in sorted(stage, key=lambda c: c["date"]):
            a, b = draw_players(c)
            if decided(ctx, c):
                percent = 100 if a.get("winner") else 0
            else:
                percent = min(99, max(1, round(100 * chance(athlete_key(a), athlete_key(b)))))
            for p, value in ((a, percent), (b, 100 - percent)):
                label = name_of(p)
                entries.append(f"{label[:LABEL_CHARS]}:{value}")
        return title, ",".join(entries)
    return None


def pick_tile(ctx, lead, current, upcoming):
    slams = [e for e in current + upcoming
             if tournament_info(e)[1] in ("Grand Slam", "Finals")
             and main_start_date(e) <= (ctx.now + timedelta(days=45)).date()]
    target = slams[0] if slams else lead
    return prediction(ctx, target, current)


def prediction(ctx, target, current):
    if target:
        short, category, surface = tournament_info(target)
        slam = category == "Grand Slam"
        today_at_venue = (ctx.now + timedelta(hours=VENUE_OFFSET.get(short, 0))).date()
        ongoing = target in current and today_at_venue >= main_start_date(target)
        champion = ctx.final_winner(target) if ongoing else None
        if champion:
            final = next(c for c in singles(target) if round_name(c) == "Final")
            loser = next(p for p in final["competitors"] if p is not champion)
            return {"p_title": "CHAMPION", "p_big": f"#{ctx.rank(champion)}",
                    "p_line": ascii_text(champion["athlete"].get("shortName") or ""),
                    "p_detail": fitting(f"beat {name_of(loser)} in the final",
                                        f"beat {name_of(loser)}"),
                    "p_bars": "", "p_trend": "", "p_path": score_text(champion, loser),
                    "p_model": model_verdict(ctx, target, champion)}
        names = {}
        points = {k: r["points"] for k, r in ctx.ranks.items() if r["points"] > 0}
        lost = set()
        knockout = set()  # Players in knockout rounds of a round-robin event.
        matches = [c for c in singles(target)
                   if c["status"]["type"].get("name") not in ("STATUS_CANCELED", "STATUS_CANCELLED")]
        if ctx.replay:
            matches = [c for c in matches if parse_time(c["date"]) <= ctx.now + timedelta(hours=24)]
        for c in matches:
            round_robin = group_match(c)
            players = draw_players(c)
            if category == "Finals" and not round_robin and len(players) == 2:
                knockout.update(map(athlete_key, players))
            for p in players:
                key = athlete_key(p)
                names[key] = ascii_text(p["athlete"].get("shortName") or name_of(p))
                points[key] = ctx.points(p)
                if ctx.done(c) and p.get("winner") is False and not round_robin:
                    lost.add(key)
        field = [k for k in names if k not in lost and (len(knockout) < 4 or k in knockout)]
        size = 128 if slam else FINALS_PLACES if category == "Finals" else 0
        projected = not lost and len(field) < size
        if projected:
            announced, absent = PICK_ABSENCES.get(str(target.get("id")), ("", set()))
            if announced <= ctx.now.date().isoformat():
                field = [k for k in field if k not in absent]
            else:
                absent = set()
            order = sorted(ctx.ranks, key=lambda k: ctx.ranks[k]["rank"])
            if category == "Finals" and ctx.log.get("since"):
                qualified = [k for k, _ in race(ctx, ctx.now.year)[:FINALS_PLACES]
                             if k in ctx.ranks]
                if len(qualified) == FINALS_PLACES:
                    order = qualified
            for k in order:
                if len(field) == size:
                    break
                if k not in field and k not in absent and ctx.ranks[k]["points"] > 0:
                    field.append(k)
                    names[k] = ctx.ranks[k]["short"]
                    points[k] = ctx.ranks[k]["points"]
        if len(field) >= 2:
            field.sort(key=lambda k: (ctx.ranks.get(k, {}).get("rank", UNRANKED), k))
            rng = random.Random(ctx.seed if ctx.seed is not None else str(target.get("id")))
            strengths = ctx.pick_ratings.strengths(points, surface)
            chance = tennis_pick.match_probability(strengths, slam)
            opening = opening_round(matches, set(field))
            if category == "Finals" and len(field) == FINALS_PLACES and len(knockout) < 4:
                odds = simulate_finals(field, chance, rng)
            else:
                odds = tennis_pick.knockout_odds(field, chance, rng, opening,
                                                 seeded=projected and slam and len(field) == 128)
            chances = sorted(odds.items(), key=lambda kv: (-kv[1], -strengths[kv[0]]))
            label = SLAM_ABBREVIATIONS.get(short, short.upper()[:10])
            leader = chances[0][0]
            detail = ", ".join(f"{last_name(names[k])} {round(c * 100)}%" for k, c in chances[1:3])
            if len(detail) > 22 and len(chances) > 1:  # About a tile's width.
                detail = f"then {last_name(names[chances[1][0]])} {round(chances[1][1] * 100)}%"
            record_pick(ctx, target, label, chances, last_name(names[leader]), ongoing)
            trend, movement = trend_text(ctx, target, chances, names, projected, lost)
            tile = {"p_title": ascii_text(f"{label} {'ODDS' if ongoing else 'PICK'}", 15),
                    "p_big": f"{round(chances[0][1] * 100)}%",
                    "p_line": names[leader],
                    "p_detail": detail,
                    "p_bars": ",".join(f"{last_name(names[k])[:LABEL_CHARS]}:{round(c * 100)}"
                                       for k, c in chances[:3]),
                    "p_trend": trend,
                    "p_change": movement,
                    "p_path": "Projected draw" if projected else
                    path_text(ctx, target, leader, ongoing, len(field))}
            bracket = draw_of(ctx, matches, chance) if ongoing and not movement else None
            if bracket:
                tile["p_title"], tile["p_draw"] = bracket
                tile["p_path"] = f"Title: {last_name(names[leader])} {round(odds[leader] * 100)}%"
            return tile
    return {"p_title": "TITLE OUTLOOK", "p_big": "--",
            "p_line": ascii_text(tournament_info(target)[0], 27) if target else "Next title",
            "p_detail": "Waiting for a usable field"}


def upset(ctx):
    best = None
    for event, c, winner, loser in ctx.results(3 * 24):
        if c["status"]["type"].get("name") != "STATUS_FINAL":
            continue
        w, l = ctx.rank(winner), ctx.rank(loser)
        if l <= 30 and w - l >= 15 and (not best or w - l > best[0]):
            best = (w - l, w, l, winner, loser, event, c)
    if not best:
        return None
    _, w, l, winner, loser, event, c = best
    short = tournament_info(event)[0]
    label, stage = SLAM_ABBREVIATIONS.get(short, short), round_short(round_name(c))
    return {"x_title": "UPSET", "x_big": f"#{w}" if w != UNRANKED else "WIN",
            "x_line": name_of(winner), "x_detail": f"beat #{l} {name_of(loser)}",
            "x_score": fitting(f"{label} {stage}: {score_text(winner, loser)}",
                               f"{label} {stage}"),
            "_at": started(c), "_loser": name_of(loser)}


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
            "x_score": score_text(winner, loser), "_at": started(c)}


def bagels(ctx):
    count, by_player, latest = 0, {}, 0
    for _, c, winner, loser in ctx.results(7 * 24):
        for side, other in ((winner, loser), (loser, winner)):
            n = sum(1 for a, b in sets_of(side, other) if a == 6 and b == 0)
            count += n
            if n:
                by_player[name_of(side)] = by_player.get(name_of(side), 0) + n
                latest = max(latest, started(c))
    if count < 3:
        return None
    best = max(by_player.items(), key=lambda kv: kv[1])
    return {"x_title": "BAGELS", "x_big": str(count), "x_line": "6-0 sets",
            "x_detail": "in the last 7 days",
            "x_score": f"Most: {best[0]} ({best[1]})" if best[1] > 1 else "", "_at": latest}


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
                    "x_score": score_text(winner, loser), "_at": started(c)}
    return None


def tiebreaks(ctx):
    won, played, latest = {}, {}, {}
    for _, c, winner, loser in ctx.results(7 * 24):
        for side, other in ((winner, loser), (loser, winner)):
            for a, b in sets_of(side, other):
                if {a, b} == {6, 7}:
                    played[name_of(side)] = played.get(name_of(side), 0) + 1
                    if a == 7:
                        won[name_of(side)] = won.get(name_of(side), 0) + 1
                        latest[name_of(side)] = max(latest.get(name_of(side), 0), started(c))
    if not won:
        return None
    name, count = max(won.items(), key=lambda kv: kv[1])
    if count < 3:
        return None
    return {"x_title": "TIEBREAKS", "x_big": str(count), "x_line": name,
            "x_detail": "won in last 7 days", "x_score": f"of {played[name]} played",
            "_at": latest[name]}


def climber(ctx):
    climbers = [r for r in ctx.ranks.values()
                if r["rank"] <= 100 and r["previous"] and r["previous"] - r["rank"] >= 5]
    if not climbers:
        return None
    top = max(climbers, key=lambda r: r["previous"] - r["rank"])
    return {"x_title": "CLIMBER", "x_big": f"+{top['previous'] - top['rank']}",
            "x_line": top["short"], "x_detail": f"now #{top['rank']} - was #{top['previous']}"}


def started(c):
    return int(parse_time(c["date"]).timestamp())


def win_streak(ctx):
    """The longest current winning streak in the top 20 (6 or more)."""
    best = None
    for key, (count, at) in ctx.log.get("streak", {}).items():
        entry = ctx.ranks.get(key)
        if (entry and entry["rank"] <= 20 and count >= 6
                and ctx.now.timestamp() - at < 30 * 86400 and (not best or count > best[0])):
            best = (count, at, entry, key)
    if not best:
        return None
    count, at, entry, key = best
    last = ctx.log.get("last", {}).get(key) or {}
    return {"x_title": "WIN STREAK", "x_big": str(count), "x_line": entry["short"],
            "x_detail": "wins in a row",
            "x_score": fitting(f"Last: beat {last['opp']}", f"beat {last['opp']}")
            if last.get("won") else "", "_at": at}


def qualifier_run(ctx, current):
    """The deepest run (two or more main-draw wins) by a qualifier or lucky
    loser in a tournament running or ended in the last two days."""
    best = None
    for event in ctx.events:
        ended = parse_time(event["endDate"])
        if event not in current and not ctx.now - timedelta(days=2) <= ended <= ctx.now:
            continue
        entrants, out = set(), set()
        for c in qualifying(event):
            for p in c.get("competitors", []):
                if p.get("athlete"):
                    entrants.add(athlete_key(p))
            pair = decided(ctx, c)
            if pair and "final" in round_name(c).lower():
                out.add(athlete_key(pair[1]))
        runs = {}  # Key -> [wins, best beaten rank, beaten name, latest match, player].
        for c in sorted(singles(event), key=lambda c: c["date"]):
            for p in c.get("competitors", []):
                key = athlete_key(p)
                if not p.get("athlete") or key not in entrants:
                    continue
                if ctx.replay and parse_time(c["date"]) > ctx.now:
                    continue
                run = runs.setdefault(key, [0, UNRANKED + 1, "", c, p])
                run[3], run[4] = c, p
                pair = decided(ctx, c)
                if pair and athlete_key(pair[0]) == key:
                    run[0] += 1
                    if ctx.rank(pair[1]) < run[1]:
                        run[1], run[2] = ctx.rank(pair[1]), name_of(pair[1])
        for key, (wins, rank, beaten, c, p) in runs.items():
            score = (wins, PRIORITY.get(tournament_info(event)[1], 0))
            if wins >= 2 and (not best or score > best[0]):
                best = (score, key in out, rank, beaten, c, p, event)
    if not best:
        return None
    _, lucky, rank, beaten, c, p, event = best
    pair = decided(ctx, c)
    alive = not pair or athlete_key(pair[0]) == athlete_key(p)
    title = alive and pair and round_name(c) == "Final"
    short = tournament_info(event)[0]
    if title:
        foot = f"{short} champion"
    elif alive:
        foot = f"{short} - still in"
    else:
        foot = fitting(f"{short} - lost to {name_of(pair[0])}", f"lost to {name_of(pair[0])}")
    return {"x_title": "LUCKY LOSER" if lucky else "QUALIFIER RUN",
            "x_big": "TITLE" if title else round_short(round_name(c)),
            "x_line": ascii_text(p["athlete"].get("shortName") or ""),
            "x_detail": (fitting(f"beat #{rank} {beaten}", f"beat {beaten}") if rank < UNRANKED
                         else f"beat {beaten}" if beaten else ""),
            "x_score": foot, "_at": started(c)}


SURFACE_TITLES = {"hard": ("BEST ON HARD", "on hard"), "clay": ("BEST ON CLAY", "on clay"),
                  "grass": ("BEST ON GRASS", "on grass"), "indoor": ("BEST INDOORS", "indoors")}


def surface_leader(ctx, surface):
    """This season's best win-loss record (8 or more matches) on `surface`."""
    if surface not in SURFACE_TITLES:
        return None
    records = ctx.log.get("surface", {}).get(str(ctx.now.year), {})
    found = sorted(((w / (w + l), w, l, key) for key, by_surface in records.items()
                    if key in ctx.ranks for w, l in [by_surface.get(surface, [0, 0])]
                    if w + l >= 8), reverse=True)
    if not found:
        return None
    share, w, l, key = found[0]
    title, where = SURFACE_TITLES[surface]
    foot = ""
    if len(found) > 1:
        _, w2, l2, key2 = found[1]
        foot = f"Next: {player_name(ctx, key2)} {w2}-{l2}"
    return {"x_title": title, "x_big": f"{w}-{l}", "x_line": ctx.ranks[key]["short"],
            "x_detail": fitting(f"{round(share * 100)}% {where} in {ctx.now.year}",
                                f"{round(share * 100)}% {where}"),
            "x_score": fitting(foot, "")}


def defended(ctx, events):
    """Points earned at last year's editions of `events`: key -> (points,
    where), fetched once a day."""
    names = sorted({tournament_info(e)[0] for e in events if counted(e)})
    if not names:
        return {}
    today = ctx.now.date().isoformat()
    cache = (ctx.state or {}).get("defend") or {}
    if cache.get("day") == today and cache.get("names") == names:
        return {k: tuple(v) for k, v in cache.get("points", {}).items()}
    then = ctx.now.date() - timedelta(days=364)
    window = f"{then - timedelta(days=21):%Y%m%d}-{then + timedelta(days=14):%Y%m%d}"
    try:
        found = get(f"scoreboard?dates={window}").get("events", [])
    except (OSError, ValueError) as error:
        print(f"defended: {error}", file=sys.stderr)
        return {}
    points = {}
    for event in found:
        short = tournament_info(event)[0]
        if short not in names or main_start_date(event).year != then.year:
            continue
        label = SLAM_ABBREVIATIONS.get(short, short)
        for key, (value, stage) in points_of(ctx, event).items():
            where = f"won {label} {then.year}" if stage == "W" else f"{stage} {label} {then.year}"
            if value > points.get(key, (0, ""))[0]:
                points[key] = (value, where)
    if ctx.state is not None:
        ctx.state["defend"] = {"day": today, "names": names,
                               "points": {k: list(v) for k, v in points.items()}}
    return points


def to_defend(ctx, events):
    """The top-30 player with the most points from last year's editions of
    this week's tournaments (250 or more)."""
    found = [(value, where, key) for key, (value, where) in defended(ctx, events).items()
             if key in ctx.ranks and ctx.ranks[key]["rank"] <= 30]
    if not found:
        return None
    value, where, key = max(found)
    if value < 250:
        return None
    entry = ctx.ranks[key]
    return {"x_title": "TO DEFEND", "x_big": str(value), "x_line": entry["short"],
            "x_detail": where, "x_score": f"of {int(entry['points']):,} points"}


def field_update(ctx, events, pick):
    for event in events:
        short, _, _ = tournament_info(event)
        announced, absences = PICK_ABSENCES.get(str(event.get("id")), ("", set()))
        if (pick["p_title"] == f"{SLAM_ABBREVIATIONS.get(short, short)} PICK"
                and announced <= ctx.now.date().isoformat() and absences):
            if name := player_name(ctx, min(absences)):
                return {"x_title": "FIELD UPDATE", "x_big": "OUT", "x_line": name,
                        "x_detail": short, "x_score": "Confirmed by organiser"}
    return None


def season_context(ctx, current, upcoming, pick):
    today = ctx.now.date()
    following = min(((main_start_date(e), tournament_info(e)) for e in upcoming + current
                     if tournament_info(e)[1] == "Grand Slam" and main_start_date(e) > today),
                    default=None)
    running = next((tournament_info(e)[0] for e in current
                    if tournament_info(e)[1] == "Grand Slam"
                    and main_start_date(e) <= today), None)
    if running:
        return {"x_title": "SEASON CONTEXT", "x_big": "--", "x_line": running,
                "x_detail": "No standout story today"}
    if not following:
        estimated = estimated_slam(ctx)
        if estimated:
            name, days = estimated
            return {"x_title": "SEASON CONTEXT", "x_big": f"{days}d", "x_line": name,
                    "x_detail": "Estimated Slam start"}
    if following:
        first, (name, _, surface) = following
        days = (first - today).days
        if pick["p_title"] != f"{SLAM_ABBREVIATIONS.get(name, name)} PICK":
            return {"x_title": "SEASON CONTEXT", "x_big": f"{days}d", "x_line": name,
                    "x_detail": "Until the next Slam"}
        return {"x_title": "SEASON CONTEXT", "x_big": f"{days}d", "x_line": f"{surface.title()} courts",
                "x_detail": "Until main draw play"}
    return {"x_title": "SEASON CONTEXT", "x_big": "--", "x_line": "No major change",
            "x_detail": "Watching the next draw"}


def extra_tile(ctx, lead, current, upcoming, pick, watch):
    """Tile 3: use priority tiers, not a rotation that can hide a strong story."""
    week = current + [e for e in upcoming
                      if main_start_date(e) <= (ctx.now + timedelta(days=6)).date()]
    surface = tournament_info(lead)[2] if lead else ""
    featured = {name_of(p) for p in watch[2:4]} if watch else set()
    candidates = (lambda: race_story(ctx, current), lambda: field_update(ctx, current + upcoming, pick),
                  lambda: to_defend(ctx, week),
                  lambda: qualifier_run(ctx, current), lambda: upset(ctx),
                  lambda: surface_leader(ctx, surface), lambda: comeback(ctx),
                  lambda: win_streak(ctx), lambda: marathon(ctx), lambda: tiebreaks(ctx),
                  lambda: bagels(ctx), lambda: climber(ctx))
    for build_fact in candidates:
        fact = build_fact()
        if not fact:
            continue
        if "_at" in fact and ctx.now.timestamp() - fact["_at"] > 3 * 86400:
            continue
        if any(re.search(rf"\b{re.escape(name)}\b",
                         " ".join(fact.get(k, "") for k in ("x_line", "x_detail", "x_score")),
                         re.I) for name in featured if name):
            continue
        move = pick.get("p_change", "")
        if fact["x_title"] == "UPSET" and re.fullmatch(
                rf"{re.escape(fact['_loser'])} -\d+pt OUT", move):
            continue
        return {k: v for k, v in fact.items() if not k.startswith("_")}
    return season_context(ctx, current, upcoming, pick)


def sport_headline(event, pick, extra):
    if pick.get("p_change"):
        return "Where the title race shifted"
    if event.get("e_match"):
        return "The matchup the rankings don't settle"
    if extra["x_title"] == "FIELD UPDATE":
        return "A confirmed absence changes the field"
    if extra["x_title"] != "SEASON CONTEXT":
        return "The story behind the scoreboard"
    return "ATP outlook: what to watch next"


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


def estimated_slam(ctx):
    """Next main draw using the saved calendar markers or typical dates."""
    today = ctx.now.date()
    kept = (ctx.state or {}).get("markers", {})
    for year in (today.year, today.year + 1):
        days = dict(DEFAULT_MARKERS)
        days.update(kept.get(str(year), {}))
        for label in ("AO", "RG", "WIM", "USO"):
            first = date(year, 1, 1) + timedelta(days=days[label] - 1)
            if first > today:
                return SLAM_NAMES[label], (first - today).days
    return None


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


def core_rankings(now, replay):
    path = f"{CORE}/leagues/atp"
    if not replay:
        refs = fetch(f"{path}/rankings?limit=1").get("items", [])
        ref = refs[0].get("$ref", "") if refs else ""
        match = re.fullmatch(r"/v2/sports/tennis/leagues/atp/"
                             r"(seasons/\d{4}/types/2/weeks/\d+/rankings/1)",
                             urllib.parse.urlparse(ref).path)
        if not match:
            raise ValueError("ESPN Core returned no ATP ranking reference")
        return fetch(f"{path}/{match[1]}")
    for weeks_ago in range(3):
        year, week, _ = (now.date() - timedelta(weeks=weeks_ago)).isocalendar()
        try:
            data = fetch(f"{path}/seasons/{year}/types/2/weeks/{week}/rankings/1", attempts=1)
        except urllib.error.HTTPError as error:
            if error.code != 404:
                raise
            continue
        if data.get("ranks") and parse_time(data["lastUpdated"]) <= now:
            return data
    raise ValueError(f"no dated ATP rankings available before {now.date()}")


def core_player_names(entries, events, state):
    names = {}
    if state:
        names.update(state.get("log", {}).get("names", {}))
        names.update(state.get("ranking_names", {}))
    for event in events:
        for c in singles(event) + qualifying(event):
            for p in draw_players(c):
                if p["athlete"].get("shortName"):
                    names[athlete_key(p)] = ascii_text(p["athlete"]["shortName"])

    def resolve(key):
        p = fetch(f"{CORE}/athletes/{key}", attempts=1)
        return ascii_text(p.get("shortName") or p["displayName"])

    missing = [key for key, _ in entries if key not in names]
    if missing:
        with ThreadPoolExecutor(max_workers=8) as pool:
            names.update(zip(missing, pool.map(resolve, missing)))
    return {key: names[key] for key, _ in entries}


def load_rankings(now, replay, events, state):
    # The site endpoint can return an empty list at the turn of the season.
    current = []
    if not replay:
        try:
            current = get("rankings", attempts=1).get("rankings", [])
        except (OSError, ValueError) as error:
            print(f"ESPN site rankings unavailable: {error}", file=sys.stderr)
    if current and current[0].get("ranks"):
        entries = [(p["athlete"]["id"], p) for p in current[0]["ranks"]]
        names = {key: ascii_text(p["athlete"].get("shortname") or p["athlete"]["displayName"])
                 for key, p in entries}
    else:
        snapshot = core_rankings(now, replay)
        entries = []
        for p in snapshot.get("ranks", []):
            path = urllib.parse.urlparse(p["athlete"]["$ref"]).path
            if match := re.fullmatch(r"/v2/sports/tennis/athletes/(\d+)", path):
                entries.append((match[1], p))
        if not entries:
            raise ValueError("ESPN Core returned no ATP rankings")
        print(f"Using ESPN Core ATP rankings from {snapshot['lastUpdated']}", file=sys.stderr)
        names = core_player_names(entries, events, state)
    if state is not None:
        state["ranking_names"] = names
    return {key: {"rank": int(p["current"]), "previous": int(p.get("previous") or 0),
                  "points": float(p.get("points") or 0), "short": names[key]}
            for key, p in entries}


def build(now, favourites, seed=None, replay=False, state=None):
    window = f"{(now - timedelta(days=10)):%Y%m%d}-{(now + timedelta(days=60)):%Y%m%d}"
    events = get(f"scoreboard?dates={window}").get("events", [])
    ranks = load_rankings(now, replay, events, state)
    ctx = Context(now, replay, ranks, events, state, favourites, seed)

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

    digest = {"v": 1, "generated": int(now.timestamp()), "year": season}
    bootstrap(ctx)
    absorb(ctx, events)
    absorb_pick_matches(ctx, events, ctx.log.setdefault("pick_matches", {}))
    update_picks(ctx)
    watch = match_to_watch(ctx, current + upcoming)
    event = event_tile(ctx, lead, watch)
    pick = pick_tile(ctx, lead, current, upcoming)
    extra = extra_tile(ctx, watch[0] if watch else lead, current, upcoming, pick, watch)
    for tile in (event, pick, extra):
        digest.update(tile)
    digest["story"] = ascii_text(sport_headline(event, pick, extra), 90)
    digest.update(strip(ctx, season))
    digest["note"] = "H2H: tracked ATP matches" if event.get("e_h2h") else "PICK: model estimates"
    prune(ctx)
    return digest


def load_state(path):
    try:
        with open(path, encoding="utf-8") as f:
            state = json.load(f)
        return state if isinstance(state, dict) else {}
    except (OSError, ValueError):
        return {}


def write_atomically(path, text):
    path = os.path.abspath(path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    temporary = path + ".tmp"
    try:
        with open(temporary, "w", encoding="utf-8") as output:
            output.write(text)
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.remove(temporary)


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
    # Serialise both before writing either, so a failure leaves both files as
    # they were; each is then replaced atomically.
    state_text = json.dumps(state, separators=(",", ":")) if args.state else None
    write_atomically(args.output, text)
    if state_text is not None:
        write_atomically(args.state, state_text)
    print(json.dumps(digest, indent=1))


if __name__ == "__main__":
    main()
