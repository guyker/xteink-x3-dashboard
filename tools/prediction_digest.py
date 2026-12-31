"""Publish a topic-focused Polymarket and Kalshi snapshot for the X3.

Four rows. The first `mine` come from the topics in prediction_config.json
(Polymarket event tags and Kalshi series), at most `per_topic` per topic unless
too few qualify. The rest are the hottest markets on any topic. Heat is 24-hour
volume relative to the median of the same venue's candidates (Polymarket
counts dollars, Kalshi contracts), weighted by the 24-hour price move, with a
boost for the configured topics; each hot row says whether a big move or heavy
trading put it there. A mutually exclusive Polymarket event (one outcome wins,
such as a Fed decision) is one row: its leading outcome and the runner-up.
Contracts ending within `min_days`, priced outside `min_price`..`max_price`,
block-listed, or repeating an event (or the same topic's event on the other
venue) are skipped. Each row carries a nine-point, three-hourly price history
whose last point is the current bid-ask midpoint, and rows first listed in the
last six hours are marked new (prediction-state.json keeps when each event was
first and last listed).
"""

import argparse
from datetime import datetime
from decimal import Decimal, InvalidOperation, ROUND_HALF_UP
import json
from pathlib import Path
import time
import unicodedata
from urllib.error import URLError
from urllib.parse import urlencode

from trends_digest import fetch, load_state, write_atomically

GAMMA = "https://gamma-api.polymarket.com"
DATA = "https://data-api.polymarket.com/v2"
KALSHI = "https://external-api-read.kalshi.com/trade-api/v2"
CONFIG = Path(__file__).with_name("prediction_config.json")
VERSION = 2
TITLE_BYTES = 79
LABEL_BYTES = 23
ROWS = 4
TOPICS = 5
POINTS = 9
STEP = 3 * 3600
TOLERANCE = 5400
MAX_DIGEST_BYTES = 2048
MAX_VOLUME = 2**32 - 1
SAME_EVENT_SECONDS = 3 * 86400
MIN_RUNNER = 50
WHY_MOVE, WHY_VOLUME = 1, 2
STATE_VERSION = 1
NEW_SECONDS = 6 * 3600
FORGET_SECONDS = 48 * 3600


def read(host, path, **params):
    return json.loads(fetch(f"{host}/{path}?{urlencode(params)}"))


def price(value):
    """Hundredths of a percentage point; missing is distinct from zero."""
    try:
        number = Decimal(str(value))
        if number.is_finite() and 0 <= number <= 1:
            return int((number * 10000).quantize(Decimal(1), rounding=ROUND_HALF_UP))
    except InvalidOperation:
        pass
    return None


def number(value):
    try:
        result = float(value)
    except (TypeError, ValueError):
        return 0.0
    return result if result == result and abs(result) != float("inf") else 0.0


def timestamp(text):
    try:
        return int(datetime.fromisoformat(str(text).replace("Z", "+00:00")).timestamp())
    except ValueError:
        return None


def title(text, limit=TITLE_BYTES):
    if not isinstance(text, str):
        return ""
    text = text.translate(str.maketrans({"°": " deg ", "’": "'", "–": "-", "—": "-"}))
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode()
    text = " ".join("".join(c for c in text if c.isprintable() or c.isspace()).split())
    return text if len(text) <= limit else text[:limit - 3].rstrip() + "..."


def midpoint(item):
    return (item["bid"] + item["ask"] + 1) // 2


def load_config(path=CONFIG):
    with open(path, encoding="utf-8") as source:
        config = json.load(source)
    codes = [topic.get("code") for topic in config.get("topics", [])]
    if any(not isinstance(code, int) or not 1 <= code <= TOPICS for code in codes) or \
            len(set(codes)) != len(codes):
        raise ValueError(f"prediction config: topic codes must be distinct 1..{TOPICS}")
    if not 0 <= config.get("mine", 0) <= ROWS:
        raise ValueError(f"prediction config: mine must be 0..{ROWS}")
    return config


def quote(raw, venue):
    """A tradable binary Yes quote, or None."""
    poly = venue == 1
    label = title(raw.get("question" if poly else "title"))
    bid = price(raw.get("bestBid" if poly else "yes_bid_dollars"))
    ask = price(raw.get("bestAsk" if poly else "yes_ask_dollars"))
    if not label or bid is None or ask is None or not 0 < bid <= ask < 10000 or ask - bid > 1000:
        return None
    item = dict(title=label, bid=bid, ask=ask, venue=venue, topic=0, token=None, series=None)
    if poly:
        if raw.get("closed") or raw.get("acceptingOrders") is not True:
            return None
        try:
            outcomes = json.loads(raw.get("outcomes") or "[]")
            ids = raw.get("positionIds") if raw.get("version") == "v2" else json.loads(
                raw.get("clobTokenIds") or "[]")
        except (TypeError, ValueError):
            return None
        if outcomes != ["Yes", "No"] or not isinstance(ids, list) or len(ids) != 2:
            return None
        token = ids[0]
        if not isinstance(token, str) or not token.isascii() or not token.isdecimal():
            return None
        volume = number(raw.get("volume24hr"))
        item.update(token=token, end=timestamp(raw.get("endDate")), volume=volume,
                    dollars=volume, change=number(raw.get("oneDayPriceChange")) * 100,
                    label=title(raw.get("groupItemTitle"), LABEL_BYTES))
    else:
        if raw.get("status") != "active" or not raw.get("ticker"):
            return None
        before = [price(raw.get(key)) for key in ("previous_yes_bid_dollars",
                                                   "previous_yes_ask_dollars")]
        change = 0.0
        if None not in before and before[0] > 0:
            change = ((bid + ask) - sum(before)) / 200
        contracts = number(raw.get("volume_24h_fp"))
        # A contract pays $1, so contracts at the Yes price approximate dollars.
        item.update(ticker=raw["ticker"], end=timestamp(raw.get("close_time")),
                    volume=contracts, dollars=contracts * (bid + ask) / 20000,
                    change=change, group=raw.get("event_ticker") or raw["ticker"],
                    label=title(raw.get("yes_sub_title"), LABEL_BYTES))
    return item


def eligible(item, config, now):
    if not item or not item.get("end") or item["end"] - now < config["min_days"] * 86400:
        return False
    if not config["min_price"] <= (item["bid"] + item["ask"]) / 2 <= config["max_price"]:
        return False
    text = item["title"].lower()
    return not any(word.lower() in text for word in config.get("block_words", []))


def topic_of(tags, config):
    if tags & set(config.get("exclude_tags", [])):
        return 0
    for topic in config["topics"]:
        if tags & set(topic.get("tags", [])):
            return topic["code"]
    return 0


def leading(items, heading, config, now):
    """The leading outcome of a one-winner event, with the runner-up."""
    outcomes = sorted((item for item in items if item and item["label"]),
                      key=midpoint, reverse=True)
    if len(outcomes) < 2:
        return None
    leader = dict(outcomes[0], title=title(heading), out=outcomes[0]["label"])
    if not leader["title"] or not eligible(leader, config, now):
        return None
    if midpoint(outcomes[1]) >= MIN_RUNNER:
        leader.update(alt=outcomes[1]["label"], altp=midpoint(outcomes[1]))
    return leader


def poly_candidates(events, config, now):
    """One row per Polymarket event: the leading outcome of a one-winner event,
    otherwise its busiest eligible market."""
    result = []
    for event in events:
        tags = {tag.get("slug") for tag in event.get("tags") or [] if isinstance(tag, dict)}
        best = None
        if event.get("negRisk") is True:
            best = leading([quote(raw, 1) for raw in event.get("markets") or []],
                           event.get("title"), config, now)
        if not best:
            for raw in event.get("markets") or []:
                item = quote(raw, 1)
                if eligible(item, config, now) and (not best or item["volume"] > best["volume"]):
                    best = item
        if best and event.get("id"):
            volume = max(best["volume"], number(event.get("volume24hr")))
            best.update(group=str(event["id"]), topic=topic_of(tags, config),
                        volume=volume, dollars=volume)
            result.append(best)
    return result


def kalshi_candidates(events, series, topic, config, now):
    """One row per Kalshi event in one series, as for Polymarket."""
    result = []
    for event in events:
        items = [quote(raw, 2) for raw in event.get("markets") or []]
        best = None
        if event.get("mutually_exclusive") is True:
            best = leading(items, event.get("title"), config, now)
            if best:
                best["volume"] = sum(item["volume"] for item in items if item)
                best["dollars"] = sum(item["dollars"] for item in items if item)
        if not best:
            for item in items:
                if eligible(item, config, now) and (not best or item["volume"] > best["volume"]):
                    best = item
        if best and best["volume"] >= config["kalshi_min_volume"]:
            best.update(series=series, topic=topic)
            result.append(best)
    return result


def scales(items):
    """Median 24-hour volume of each venue's candidates; volumes differ in unit."""
    volumes = {}
    for item in items:
        volumes.setdefault(item["venue"], []).append(item["volume"])
    return {venue: max(sorted(values)[len(values) // 2], 1.0)
            for venue, values in volumes.items()}


def heat(item, config, scale, boost=1):
    return (item["volume"] / scale[item["venue"]] *
            (1 + abs(item["change"]) / config["move_scale"]) * boost)


def duplicate(item, rows):
    return any((row["venue"], row["group"]) == (item["venue"], item["group"]) or
               (row["venue"] != item["venue"] and row["topic"] and row["topic"] == item["topic"]
                and abs(row["end"] - item["end"]) <= SAME_EVENT_SECONDS)
               for row in rows)


def unique(items, config):
    result = {}
    for item in items:
        if item["venue"] == 2 or item["volume"] >= config["min_volume"]:
            result.setdefault((item["venue"], item["group"]), item)
    return list(result.values())


def select(mine_pool, hot_pool, config):
    """Returns the rows and how many of them are from the configured topics."""
    rows = []
    mine = unique((item for item in mine_pool if item["topic"]), config)
    scale = scales(mine)
    mine.sort(key=lambda item: heat(item, config, scale), reverse=True)
    for capped in (True, False):
        for item in mine:
            if len(rows) >= config["mine"]:
                break
            if capped and sum(row["topic"] == item["topic"] for row in rows) >= config["per_topic"]:
                continue
            if not duplicate(item, rows):
                rows.append(item)
    count = len(rows)
    hot = unique(hot_pool, config)
    scale = scales(hot)
    hot.sort(key=lambda item: heat(item, config, scale,
                                   config["hot_boost"] if item["topic"] else 1), reverse=True)
    for item in hot:
        if len(rows) >= ROWS:
            break
        if not duplicate(item, rows):
            rows.append(item)
    if not rows:
        raise ValueError("No eligible prediction markets")
    return rows, count


def why(slots, config):
    """Big move when the 24-hour window moved at least `move_scale` points."""
    if slots and slots[0] is not None and slots[-1] is not None and \
            abs(slots[-1] - slots[0]) >= config["move_scale"] * 100:
        return WHY_MOVE
    return WHY_VOLUME


def poly_samples(payload):
    return [(point.get("timestamp"), price(point.get("price"))) for point in payload["data"]]


def kalshi_samples(payload):
    samples = []
    for candle in payload["candlesticks"]:
        bid = price((candle.get("yes_bid") or {}).get("close_dollars"))
        ask = price((candle.get("yes_ask") or {}).get("close_dollars"))
        if bid and ask and bid <= ask:
            samples.append((candle.get("end_period_ts"), (bid + ask + 1) // 2))
    return samples


def history_points(samples, end, current=None):
    """The sample closest to each three-hour mark; gaps stay empty. `current`,
    the quote's midpoint, replaces the last point so the line ends at the
    price shown beside it."""
    start = end - (POINTS - 1) * STEP
    slots = [None] * POINTS
    distances = [TOLERANCE + 1] * POINTS
    for at, value in samples:
        if not isinstance(at, int) or value is None or not start - TOLERANCE <= at <= end:
            continue
        slot = min(max((at - start + STEP // 2) // STEP, 0), POINTS - 1)
        distance = abs(at - (start + slot * STEP))
        if distance <= distances[slot]:
            distances[slot] = distance
            slots[slot] = value
    if current is not None:
        slots[-1] = current
    return slots


def mark_new(rows, state, now):
    """Marks rows first listed within NEW_SECONDS; returns the next state.

    The state keeps, per listed event, when it was first and last listed. An
    event missing for over FORGET_SECONDS counts as new again. Without a valid
    state (first run) nothing is marked, so the screen doesn't fill with NEW.
    """
    known = isinstance(state, dict) and state.get("v") == STATE_VERSION and \
        isinstance(state.get("seen"), dict)
    seen = {}
    if known:
        for name, times in state["seen"].items():
            if isinstance(times, list) and len(times) == 2 and \
                    all(isinstance(t, int) for t in times) and now - times[1] <= FORGET_SECONDS:
                seen[name] = times
    for row in rows:
        name = f"{row['venue']}:{row['group']}"
        first = seen.get(name, [now])[0]
        row["new"] = known and now - first < NEW_SECONDS
        seen[name] = [first, now]
    return {"v": STATE_VERSION, "generated": now, "seen": seen}


def build(rows, mine, histories, generated):
    result = {"v": VERSION, "generated": generated, "mine": mine}
    for i, row in enumerate(rows[:ROWS]):
        result.update({f"m{i}_{key}": row[key]
                       for key in ("title", "venue", "topic", "bid", "ask", "end")})
        result[f"m{i}_vol"] = min(int(row.get("dollars", 0)), MAX_VOLUME)
        if row.get("new"):
            result[f"m{i}_new"] = 1
        if row.get("why"):
            result[f"m{i}_why"] = row["why"]
        if row.get("out"):
            result[f"m{i}_out"] = row["out"]
            if row.get("alt"):
                result.update({f"m{i}_alt": row["alt"], f"m{i}_altp": row["altp"]})
        slots = histories[i] if i < len(histories) else None
        # Four hex digits per point; the sentinel keeps gaps on screen.
        if slots and sum(value is not None for value in slots) >= 2:
            result[f"m{i}_hist"] = "".join(
                f"{value if value is not None else 65535:04x}" for value in slots)
    encoded = json.dumps(result, separators=(",", ":")) + "\n"
    if len(encoded.encode("utf-8")) > MAX_DIGEST_BYTES:
        raise ValueError("Prediction digest exceeds size limit")
    return encoded


def history(row, end):
    """A row's price history; a failure only drops its sparkline."""
    try:
        if row["venue"] == 1:
            payload = read(DATA, "prices-history", token_id=row["token"],
                           start=end - (POINTS - 1) * STEP - TOLERANCE, end=end,
                           bucket_seconds=1800)
            return history_points(poly_samples(payload), end, midpoint(row))
        payload = read(KALSHI, f"series/{row['series']}/markets/{row['ticker']}/candlesticks",
                       start_ts=end - (POINTS - 1) * STEP - TOLERANCE, end_ts=end,
                       period_interval=60)
        return history_points(kalshi_samples(payload), end, midpoint(row))
    except (OSError, URLError, ValueError, KeyError, TypeError):
        return None


def events(**params):
    return read(GAMMA, "events", closed="false", order="volume24hr", ascending="false", **params)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="site/prediction.json")
    parser.add_argument("--state", help="listing history (default: prediction-state.json "
                                        "next to the output)")
    parser.add_argument("--config", default=str(CONFIG))
    args = parser.parse_args()
    state_path = args.state or str(Path(args.output).resolve().with_name("prediction-state.json"))
    try:
        config = load_config(args.config)
        now = int(time.time())
        mine = []
        for topic in config["topics"]:
            for tag in topic.get("tags", []):
                mine += poly_candidates(events(tag_slug=tag, limit=20), config, now)
            for series in topic.get("kalshi", []):
                page = read(KALSHI, "events", status="open", series_ticker=series,
                            with_nested_markets="true", limit=50)
                mine += kalshi_candidates(page.get("events") or [], series, topic["code"],
                                          config, now)
        hot = poly_candidates(events(limit=40), config, now) + mine
        rows, count = select(mine, hot, config)
        end = now - now % 60
        histories = [history(row, end) for row in rows]
        for row, slots in zip(rows[count:], histories[count:]):
            row["why"] = why(slots, config)
        state = mark_new(rows, load_state(state_path), now)
        result = build(rows, count, histories, now)
        write_atomically(args.output, result)
        write_atomically(state_path, json.dumps(state, separators=(",", ":")))
    except (OSError, URLError, ValueError, KeyError, TypeError, InvalidOperation) as error:
        parser.exit(1, f"Prediction digest: {error}\n")
    print(result, end="")


if __name__ == "__main__":
    main()
