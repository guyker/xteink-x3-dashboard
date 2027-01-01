"""Match ratings and knockout forecasts for the ATP digest."""
import math
from functools import lru_cache
from statistics import median

HISTORY_DAYS = 730
SIMULATIONS = 8000
SURFACE_WEIGHT = 0.30
ELO_STEP = 32


def elo_probability(a, b):
    return 1 / (1 + 10 ** ((b - a) / 400))


def best_of_five(best_of_three):
    # Invert the best-of-three probability to get a set probability.
    s = 0.5 - math.sin(math.asin(1 - 2 * best_of_three) / 3)
    return s ** 3 * (10 - 15 * s + 6 * s ** 2)


class Ratings:
    """Train on past results in order. Recent results update the current Elo."""

    def __init__(self, matches):
        self.overall = {}
        self.surfaces = {}
        for _, winner, loser, surface, slam in sorted(matches, key=lambda m: m[0]):
            self.update(winner, loser, surface, slam)

    def update(self, winner, loser, surface, slam):
        for pool in (self.overall, self.surfaces.setdefault(surface, {})):
            a, b = pool.get(winner, 1500), pool.get(loser, 1500)
            chance = elo_probability(a, b)
            change = ELO_STEP * (1 - (best_of_five(chance) if slam else chance))
            pool[winner], pool[loser] = a + change, b - change

    def strengths(self, points, surface):
        """Use ranking points as a fallback for athletes without match history."""
        surface_ratings = self.surfaces.get(surface, {})

        def points_elo(p):
            return 360 * math.log10(p)

        offset = median([self.overall[k] - points_elo(p) for k, p in points.items()
                         if k in self.overall] or [1500 - points_elo(1000)])
        result = {}
        for key, value in points.items():
            overall = self.overall.get(key)
            if overall is None:
                result[key] = offset + points_elo(value)
            else:
                on_surface = surface_ratings.get(key, overall)
                result[key] = overall + SURFACE_WEIGHT * (on_surface - overall)
        return result


def match_probability(strengths, slam):
    @lru_cache(maxsize=None)
    def chance(a, b):
        p = elo_probability(strengths[a], strengths[b])
        return best_of_five(p) if slam else p

    return chance


def seeded_slots(players, rng):
    """A projected Slam draw: 32 seeds in their protected bracket sections."""
    seeds, unseeded = players[:32], players[32:]
    for first, end in ((2, 4), (4, 8), (8, 12), (12, 16), (16, 24), (24, 32)):
        band = seeds[first:end]
        rng.shuffle(band)
        seeds[first:end] = band
    rng.shuffle(unseeded)
    order = [1, 2]
    while len(order) < len(seeds):
        order = [s for i in order for s in (i, 2 * len(order) + 1 - i)]
    return [player for i, s in enumerate(order)
            for player in (seeds[s - 1], *unseeded[3 * i:3 * i + 3])]


def knockout_odds(players, chance, rng, opening=None, seeded=False):
    """Respect published matchups; project the path when links aren't known."""
    def play(a, b):
        return a if rng.random() < chance(a, b) else b

    if len(players) == 2:
        p = chance(*players)
        return dict(zip(players, (p, 1 - p)))
    wins = dict.fromkeys(players, 0)
    for _ in range(SIMULATIONS):
        if opening is not None:
            field = [slot[0] if len(slot) == 1 else play(*slot) for slot in opening]
        elif seeded:
            field = seeded_slots(players, rng)
        else:
            field = list(players)
        while len(field) > 1:
            if not seeded:
                rng.shuffle(field)
            bye = [field.pop()] if len(field) % 2 else []
            field = bye + [play(a, b) for a, b in zip(field[::2], field[1::2])]
        wins[field[0]] += 1
    return {key: count / SIMULATIONS for key, count in wins.items()}
