"""Build tennis.json, the ATP digest shown on the X3 Sport dashboard.

Reads ESPN's public (undocumented) ATP endpoints and writes one small, flat,
ASCII-only JSON object that the firmware parses (see src/sport.h):

  story        newest ATP headline
  e_*          tile 1: the next tournament, or during one its featured match
  p_*          tile 2: title chances for the next notable tournament
  x_*          tile 3: the week's biggest upset, else an upset watch, the
               biggest ranking climber or the world No. 1
  segments     surface season strip, days of the year
  markers      Grand Slams and the ATP Finals on the strip

Title chances are a simple v1 model, not betting odds: each match is won with
probability p = 1 / (1 + (points_b / points_a) ** 0.9) from ranking points, and
the remaining field is simulated as a randomly drawn knockout 4000 times. The
ATP Finals are simulated as two round-robin groups and semi-finals; results
already played in the groups are not counted.

The keys and their size limits are listed at the top of src/sport.h; change
both together.

Usage: python tools/tennis_digest.py --output site/tennis.json
Optional favourite players (last names, comma separated) are featured first:
  TENNIS_FAVOURITES="Sinner,Alcaraz"
Standard library only.
"""
import argparse
import json
import os
import random
import re
import sys
import time
import unicodedata
import urllib.request
from datetime import datetime, timedelta, timezone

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
# Approximate days of the year; replaced by ESPN dates when they are known.
DEFAULT_MARKERS = {"AO": 20, "RG": 150, "WIM": 186, "USO": 245, "FINALS": 318}
SEGMENTS = "hard:1-90,clay:91-160,grass:161-195,hard:196-280,indoor:281-327"
UNRANKED = 999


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


def rank_of(competitor, ranks):
    current = (competitor.get("curatedRank") or {}).get("current")
    if current:
        return int(current)
    entry = ranks.get(competitor.get("athlete", {}).get("id") or competitor.get("id"))
    return entry["rank"] if entry else UNRANKED


def status(competition, now, replay):
    """(state, completed); in a replay, matches after `now` are still to play."""
    kind = competition["status"]["type"]
    if replay and parse_time(competition["date"]) > now:
        return "pre", False
    return kind["state"], bool(kind["completed"])


def win_probability(points_a, points_b):
    return 1 / (1 + (points_b / points_a) ** EXPONENT)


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
                survivors.append(a if rng.random() < win_probability(a[1], b[1]) else b)
            players = survivors
        wins[players[0][0]] += 1
    return {name: count / SIMULATIONS for name, count in wins.items()}


def play(a, b, rng):
    return a if rng.random() < win_probability(a[1], b[1]) else b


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


def build(now, favourites, rng, replay=False):
    rankings = get("rankings")["rankings"][0]["ranks"]
    ranks = {}
    for entry in rankings:
        athlete = entry["athlete"]
        ranks[athlete["id"]] = {
            "rank": int(entry["current"]), "previous": int(entry.get("previous") or 0),
            "points": float(entry.get("points") or 0),
            "short": ascii_text(athlete.get("shortname") or athlete.get("displayName", "")),
        }
    floor_points = min((r["points"] for r in ranks.values() if r["points"] > 0),
                       default=2.0) / 2

    def points_of(competitor):
        entry = ranks.get(competitor.get("athlete", {}).get("id") or competitor.get("id"))
        return entry["points"] if entry and entry["points"] > 0 else floor_points

    window = f"{(now - timedelta(days=10)):%Y%m%d}-{(now + timedelta(days=60)):%Y%m%d}"
    events = get(f"scoreboard?dates={window}").get("events", [])
    news = get("news").get("articles", [])

    digest = {"v": 1, "generated": int(now.timestamp()), "year": now.year}
    articles = sorted((a for a in news if a.get("headline")),
                      key=lambda a: a.get("published", ""), reverse=True)
    digest["story"] = ascii_text(articles[0]["headline"], 90) if articles else "No ATP news"

    def info(event):
        return tournament_info(event)

    def priority(event):
        return PRIORITY.get(info(event)[1], 0)

    current = [e for e in events
               if parse_time(e["date"]) <= now <= parse_time(e["endDate"]) and singles(e)]
    upcoming = sorted((e for e in events if parse_time(e["date"]) > now),
                      key=lambda e: (start_date(e), -priority(e)))
    current.sort(key=priority, reverse=True)
    lead = current[0] if current else (upcoming[0] if upcoming else None)

    # Tile 1.
    tile = {"e_title": "NEXT", "e_name": "No events", "e_sub": "", "e_start": "",
            "e_surface": "", "e_round": "", "e_match": "", "e_match_utc": 0, "e_more": ""}
    if lead:
        short, category, surface = info(lead)
        tile.update(e_name=short, e_sub=category, e_surface=surface,
                    e_start=start_date(lead).isoformat())
        if current:
            tile["e_title"] = "NOW"
            others = [info(e)[0] for e in current[1:]]
        else:
            others = [info(e)[0] for e in upcoming[1:]
                      if abs((start_date(e) - start_date(lead)).days) <= 3]
        if others:
            tile["e_more"] = "+ " + ", ".join(others[:3])
        if current:
            matches = [c for c in singles(lead)
                       if status(c, now, replay)[0] in ("pre", "in")
                       and len(c.get("competitors", [])) == 2
                       and all(p.get("athlete") for p in c["competitors"])]
            if matches:
                def favourite(c):
                    return any(last_name(p["athlete"].get("shortName")).lower() in favourites
                               for p in c["competitors"])
                # A favourite's next match; else among the live matches or those
                # starting within an hour of the next one, the best ranked pair.
                pool = sorted((c for c in matches if favourite(c)), key=lambda c: c["date"])[:1]
                if not pool:
                    live = [c for c in matches if status(c, now, replay)[0] == "in"]
                    pool = live or sorted(matches, key=lambda c: c["date"])
                    first = parse_time(pool[0]["date"])
                    pool = [c for c in pool
                            if parse_time(c["date"]) <= first + timedelta(hours=1)]
                featured = min(pool, key=lambda c: sum(rank_of(p, ranks)
                                                       for p in c["competitors"]))
                names = [last_name(p["athlete"].get("shortName")) for p in featured["competitors"]]
                state = status(featured, now, replay)[0]
                round_name = ascii_text(featured.get("round", {}).get("displayName", ""))
                tile.update(e_match=f"{names[0]} v {names[1]}",
                            e_match_utc=int(parse_time(featured["date"]).timestamp()),
                            e_round=f"{round_name} - live" if state == "in" else round_name)
                rest = len(matches) - 1
                if rest > 0 and not others:
                    tile["e_more"] = f"+{rest} more matches"
    digest.update(tile)

    # Tile 2: the next notable tournament's title chances.
    slams = [e for e in current + upcoming
             if info(e)[1] in ("Grand Slam", "Finals")
             and start_date(e) <= (now + timedelta(days=45)).date()]
    target = slams[0] if slams else lead
    pick = None
    if target:
        alive = {}  # Athlete id -> (short name, points).
        lost = set()
        knockout = set()  # Players in knockout rounds of a round-robin event.
        for c in singles(target):
            round_name = c.get("round", {}).get("displayName", "").lower()
            round_robin = "robin" in round_name or "group" in round_name
            # A replay must not know knockout line-ups decided after `now`.
            known = not replay or parse_time(c["date"]) <= now
            for p in c.get("competitors", []):
                athlete = p.get("athlete")
                if not athlete:
                    continue
                key = athlete.get("id") or p.get("id") or athlete.get("shortName")
                alive[key] = (ascii_text(athlete.get("shortName") or ""), points_of(p))
                if not round_robin and known and info(target)[1] == "Finals":
                    knockout.add(key)
                # A round-robin loss does not knock a player out.
                if (status(c, now, replay)[1] and p.get("winner") is False
                        and not round_robin):
                    lost.add(key)
        names = {key: name for key, (name, _) in alive.items()}
        field = [(key, pts) for key, (_, pts) in alive.items()
                 if key not in lost and (not knockout or key in knockout)]
        if target not in current and len(alive) < 32:  # No full draw yet.
            category = info(target)[1]
            size = 128 if category == "Grand Slam" else 8 if category == "Finals" else 0
            top = [(f"rank{r['rank']}", r) for r in ranks.values() if r["rank"] <= size]
            names = {key: r["short"] for key, r in top}
            field = [(key, r["points"]) for key, r in top]
        if len(field) >= 2:
            chances = sorted(simulate(field, rng).items(), key=lambda kv: -kv[1])
            short = info(target)[0]
            label = SLAM_ABBREVIATIONS.get(short, short.upper()[:10])
            ongoing = target in current
            detail = ", ".join(f"{last_name(names[k])} {round(c * 100)}%"
                               for k, c in chances[1:3])
            if len(detail) > 22 and len(chances) > 1:  # About a tile's width.
                detail = f"then {last_name(names[chances[1][0]])} {round(chances[1][1] * 100)}%"
            pick = {"p_title": "TITLE ODDS" if ongoing else f"{label} PICK",
                    "p_big": f"{round(chances[0][1] * 100)}%",
                    "p_line": names[chances[0][0]],
                    "p_detail": detail}
    if not pick:
        top = min(ranks.values(), key=lambda r: r["rank"])
        pick = {"p_title": "WORLD NO. 1", "p_big": "#1", "p_line": top["short"],
                "p_detail": f"{int(top['points']):,} points"}
    digest.update(pick)

    # Tile 3: upset, upset watch, climber, or the world No. 1.
    extra = None
    week_ago = now - timedelta(days=7)
    best = None
    for event in events:
        for c in singles(event):
            if not status(c, now, replay)[1] or parse_time(c["date"]) < week_ago:
                continue
            players = c.get("competitors", [])
            winner = next((p for p in players if p.get("winner")), None)
            loser = next((p for p in players if p.get("winner") is False), None)
            if not winner or not loser or not loser.get("athlete"):
                continue
            w, l = rank_of(winner, ranks), rank_of(loser, ranks)
            if l <= 30 and w - l >= 15 and (not best or w - l > best[0]):
                best = (w - l, w, l, winner, event, c)
    if best:
        _, w, l, winner, event, c = best
        round_name = ascii_text(c.get("round", {}).get("displayName", ""))
        round_short = re.sub(r"Round (\d)", r"R\1", round_name)
        extra = {"x_title": "UPSET", "x_big": f"#{w}" if w != UNRANKED else "#150+",
                 "x_line": f"beat #{l}",
                 "x_detail": f"{last_name(winner['athlete'].get('shortName'))} - "
                             f"{SLAM_ABBREVIATIONS.get(info(event)[0], info(event)[0])} "
                             f"{round_short}"}
    if not extra:
        soon = now + timedelta(hours=24)
        watch = None
        for event in current + upcoming:
            for c in singles(event):
                players = c.get("competitors", [])
                if (status(c, now, replay)[0] != "pre" or len(players) != 2
                        or not all(p.get("athlete") for p in players)
                        or parse_time(c["date"]) > soon):
                    continue
                a, b = sorted(players, key=lambda p: rank_of(p, ranks))
                if rank_of(b, ranks) - rank_of(a, ranks) < 10:
                    continue
                chance = win_probability(points_of(b), points_of(a))
                if not watch or chance > watch[0]:
                    watch = (chance, a, b)
        if watch:
            chance, a, b = watch
            extra = {"x_title": "UPSET WATCH", "x_big": f"{round(chance * 100)}%",
                     "x_line": f"#{rank_of(b, ranks)} {last_name(b['athlete'].get('shortName'))}",
                     "x_detail": f"vs #{rank_of(a, ranks)} "
                                 f"{last_name(a['athlete'].get('shortName'))}"}
    if not extra:
        climbers = [r for r in ranks.values()
                    if r["rank"] <= 100 and r["previous"] and r["previous"] - r["rank"] >= 5]
        if climbers:
            top = max(climbers, key=lambda r: r["previous"] - r["rank"])
            extra = {"x_title": "CLIMBER", "x_big": f"+{top['previous'] - top['rank']}",
                     "x_line": top["short"],
                     "x_detail": f"now #{top['rank']} - was #{top['previous']}"}
    if not extra:
        leaders = sorted(ranks.values(), key=lambda r: r["rank"])[:2]
        if pick["p_title"] == "WORLD NO. 1" and len(leaders) == 2:
            gap = int(leaders[0]["points"] - leaders[1]["points"])
            extra = {"x_title": "NO. 1 LEAD", "x_big": f"+{gap}",
                     "x_line": last_name(leaders[0]["short"]),
                     "x_detail": f"points ahead of {last_name(leaders[1]['short'])}"}
        else:
            top = leaders[0]
            extra = {"x_title": "WORLD NO. 1", "x_big": "#1", "x_line": top["short"],
                     "x_detail": f"{int(top['points']):,} points"}
    digest.update(extra)

    markers = dict(DEFAULT_MARKERS)
    for event in events:
        abbreviation = SLAM_ABBREVIATIONS.get(info(event)[0])
        day = start_date(event)
        if abbreviation and day.year == now.year:
            markers[abbreviation] = day.timetuple().tm_yday
    digest["segments"] = SEGMENTS
    digest["markers"] = ",".join(f"{k}:{v}" for k, v in markers.items())
    return digest


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="site/tennis.json")
    parser.add_argument("--seed", type=int, default=None, help="random seed for tests")
    parser.add_argument("--now", default=None,
                        help="pretend time, e.g. 2026-01-20T03:00Z, to replay a past week")
    args = parser.parse_args()
    favourites = {name.strip().lower() for name in
                  os.environ.get("TENNIS_FAVOURITES", "").split(",") if name.strip()}
    now = (parse_time(args.now) if args.now else
           datetime.now(timezone.utc).replace(second=0, microsecond=0))
    digest = build(now, favourites, random.Random(args.seed), replay=bool(args.now))
    text = json.dumps(digest, ensure_ascii=True, separators=(",", ":"))
    if len(text) > 4096:
        sys.exit(f"digest too large: {len(text)} bytes")
    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
    with open(args.output, "w", encoding="ascii") as f:
        f.write(text)
    print(json.dumps(digest, indent=1))


if __name__ == "__main__":
    main()
