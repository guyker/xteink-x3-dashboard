"""Publish a bounded Polymarket and Kalshi snapshot for the X3."""

import argparse
from decimal import Decimal, InvalidOperation, ROUND_HALF_UP
import json
import time
import unicodedata
from urllib.error import URLError
from urllib.parse import urlencode

from trends_digest import fetch, write_atomically

GAMMA = "https://gamma-api.polymarket.com"
DATA = "https://data-api.polymarket.com/v2"
KALSHI = "https://external-api-read.kalshi.com/trade-api/v2"
KALSHI_SERIES = ("KXHIGHNY", "KXFEDDECISION")
TITLE_BYTES = 59
HOURS = 24
MAX_DIGEST_BYTES = 2048
BUCKET_SECONDS = 1800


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


def title(text):
    if not isinstance(text, str):
        return ""
    text = text.translate(str.maketrans({"°": " deg ", "’": "'", "–": "-", "—": "-"}))
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode()
    text = " ".join("".join(c for c in text if c.isprintable() or c.isspace()).split())
    return text if len(text) <= TITLE_BYTES else text[:TITLE_BYTES - 3].rstrip() + "..."


def quote(raw, venue):
    poly = venue == 1
    label = title(raw.get("question" if poly else "title"))
    bid = price(raw.get("bestBid" if poly else "yes_bid_dollars"))
    ask = price(raw.get("bestAsk" if poly else "yes_ask_dollars"))
    if not label or bid is None or ask is None or not 0 < bid <= ask < 10000 or ask - bid > 1000:
        return None
    if poly:
        if raw.get("closed") or raw.get("acceptingOrders") is not True:
            return None
        version = raw.get("version")
        try:
            outcomes = json.loads(raw.get("outcomes") or "[]")
            ids = raw.get("positionIds") if version == "v2" else json.loads(
                raw.get("clobTokenIds") or "[]")
        except (TypeError, ValueError):
            return None
        if outcomes != ["Yes", "No"] or not isinstance(ids, list) or len(ids) != 2:
            return None
        token = ids[0]
        if not isinstance(token, str) or not token.isascii() or not token.isdecimal():
            return None
        events = raw.get("events") or []
        group = (events[0].get("id") if events else None) or raw.get("id") or token
    else:
        if raw.get("status") != "active":
            return None
        token = None
        group = raw.get("event_ticker") or raw.get("ticker")
        if not group:
            return None
    return dict(title=label, bid=bid, ask=ask, venue=venue, token=token, group=group)


def ranked_kalshi(pages):
    candidates = []
    for page in pages:
        for raw in page["markets"]:
            item = quote(raw, 2)
            if item:
                volume = Decimal(raw.get("volume_24h_fp") or "0")
                if volume.is_finite() and volume > 0:
                    candidates.append((volume, item))
    return [item for _, item in sorted(candidates, key=lambda entry: entry[0], reverse=True)]


def select(polymarket, kalshi):
    poly = [item for raw in polymarket if (item := quote(raw, 1))]
    if not poly:
        raise ValueError("No eligible Polymarket contracts")
    ranked = ranked_kalshi(kalshi)
    rows = [poly[0]]
    for candidates in (poly, ranked, poly, ranked):
        if len(rows) == 4:
            break
        for item in candidates:
            if all((r["venue"], r["group"]) != (item["venue"], item["group"]) for r in rows):
                rows.append(item)
                break
    return rows


def history_points(payload, end):
    start = end - HOURS * 3600
    slots = [None] * (HOURS + 1)
    distances = [BUCKET_SECONDS + 1] * len(slots)
    for point in sorted(payload["data"], key=lambda point: point["timestamp"]):
        at = point["timestamp"]
        value = price(point.get("price"))
        if start <= at <= end and value is not None:
            # Use the closest half-hour sample to each hour mark; never carry
            # a value through an hour with no observations.
            slot = (at - start + BUCKET_SECONDS) // 3600
            distance = abs(at - (start + slot * 3600))
            if distance <= distances[slot]:
                distances[slot] = distance
                slots[slot] = value
    return slots


def build(rows, history, generated, history_end):
    result = {"v": 1, "generated": generated}
    for i, row in enumerate(rows):
        result.update({f"m{i}_{key}": row[key] for key in ("title", "venue", "bid", "ask")})
    slots = history_points(history, history_end)
    # Four hex digits per hourly point; the sentinel preserves gaps on screen.
    if sum(value is not None for value in slots) >= 2:
        result["history"] = "".join(f"{value if value is not None else 65535:04x}" for value in slots)
    encoded = json.dumps(result, separators=(",", ":")) + "\n"
    if len(encoded.encode("utf-8")) > MAX_DIGEST_BYTES:
        raise ValueError("Prediction digest exceeds size limit")
    return encoded


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="site/prediction.json")
    args = parser.parse_args()
    try:
        poly = read(GAMMA, "markets", closed="false", order="volume24hr", ascending="false", limit=20)
        kalshi = [read(KALSHI, "markets", status="open", series_ticker=ticker,
                       mve_filter="exclude", limit=100) for ticker in KALSHI_SERIES]
        rows = select(poly, kalshi)
        now = int(time.time())
        end = now - now % 60
        history = read(DATA, "prices-history", token_id=rows[0]["token"],
                       start=end - HOURS * 3600, end=end, bucket_seconds=BUCKET_SECONDS)
        result = build(rows, history, now, end)
        write_atomically(args.output, result)
    except (OSError, URLError, ValueError, KeyError, TypeError, InvalidOperation) as error:
        parser.exit(1, f"Prediction digest: {error}\n")
    print(result, end="")


if __name__ == "__main__":
    main()
