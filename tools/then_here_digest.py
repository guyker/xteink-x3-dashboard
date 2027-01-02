"""Publish a daily selection from the offline, sourced Hebrew newspaper calendar."""

import argparse
from datetime import date, datetime, time, timedelta
import json
from pathlib import Path
import re
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parent
ISRAEL = ZoneInfo("Asia/Jerusalem")
PAPERS = {"dav": "דבר", "hrt": "חרות", "haretz": "הארץ", "mar": "מעריב"}
DRAWABLE = re.compile(r"[א-ת׳״ 0-9():.',-]+")
AD_BYTES = 280 // 8 * 320
SUMMARY_CHARS = 210  # ThenHere::SUMMARY_CHARS


def text(value, limit=64):
    if (not isinstance(value, str) or not 1 <= len(value) <= limit or
            value != " ".join(value.split()) or not DRAWABLE.fullmatch(value) or
            not re.search("[א-ת]", value) or any(len(word) > 13 for word in value.split())):
        raise ValueError("unsupported Hebrew text or length")
    return value


def ad_id(data):
    result = 2166136261
    for byte in data:
        result = ((result ^ byte) * 16777619) & 0xFFFFFFFF
    return result


def load_calendar(entries, assets):
    if not isinstance(entries, list):
        raise ValueError("calendar must be a list")
    seen = set()
    editions, ads = [], {}
    for entry in entries:
        if not isinstance(entry, dict) or not {"paper", "date", "source", "headline"} <= entry.keys():
            raise ValueError("calendar entry is missing provenance or headline")
        paper, issued = entry["paper"], date.fromisoformat(entry["date"])
        if (paper not in PAPERS or issued < date(1948, 5, 15) or issued.year > 2099 or
                (paper, issued) in seen):
            raise ValueError("unsupported or duplicate edition")
        archive = f"https://www.nli.org.il/he/newspapers/{paper}/{issued:%Y/%m/%d}/01"
        if entry["source"].rstrip("/") != archive:
            raise ValueError("source must identify the exact NLI issue")
        seen.add((paper, issued))
        extra = entry.get("more", [])
        if not isinstance(extra, list) or len(extra) > 3:
            raise ValueError("expected up to three additional front-page headlines")
        value = {"edition": int(issued.strftime("%Y%m%d")), "paper": PAPERS[paper],
                 "headline": text(entry["headline"]), "source": archive + "/"}
        if "subhead" in entry:
            value["subhead"] = text(entry["subhead"])
        if "summary" in entry:
            value["summary"] = text(entry["summary"], SUMMARY_CHARS)
        value.update((f"more{i}", text(item)) for i, item in enumerate(extra, 1))
        if "ad" in entry:
            ad = entry["ad"]
            if (not isinstance(ad, dict) or not re.fullmatch(r"[a-z0-9-]+\.bin", ad.get("file", "")) or
                    not isinstance(ad.get("rights"), str) or not ad["rights"].strip() or
                    not isinstance(ad.get("page"), int) or not 1 <= ad["page"] <= 100):
                raise ValueError("ad needs a safe file name, permission record and page")
            bitmap = (assets / ad["file"]).read_bytes()
            identity = ad_id(bitmap)
            if (len(bitmap) != AD_BYTES or not identity or
                    (identity in ads and ads[identity] != bitmap)):
                raise ValueError("invalid ad bitmap or ID collision")
            ads[identity] = bitmap
            value.update(ad=identity, ad_page=ad["page"], ad_rights=ad["rights"])
        editions.append((issued, value))
    return editions, ads


def build(editions, today, generated):
    tomorrow = today + timedelta(days=1)
    result = {"v": 1, "generated": generated, "edition": 0,
              "from": int(datetime.combine(today, time.min, ISRAEL).timestamp()),
              "until": int(datetime.combine(tomorrow, time.min, ISRAEL).timestamp())}

    def options(target, same_weekday=False):
        return [(issued, data) for issued, data in editions if issued < today and
                (issued.month, issued.day) == (target.month, target.day) and
                (not same_weekday or issued.weekday() == target.weekday())]

    selected = options(today, True)
    friday = today.weekday() == 5 and not selected
    if friday:
        previous = today - timedelta(days=1)
        selected = options(previous, True) or options(today) or options(previous)
    if not selected:
        selected = options(today)
    if selected:
        issued, value = min(selected, key=lambda row: (-row[0].toordinal(), row[1]["source"]))
        result.update(value, fallback=int((issued.month, issued.day) != (today.month, today.day)))
    return result


def write_atomically(path, data):
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_bytes(data)
    temporary.replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--calendar", type=Path, default=ROOT / "then_here_calendar.json")
    parser.add_argument("--assets", type=Path, default=ROOT / "then_here_ads")
    parser.add_argument("--output", type=Path, default=Path("site/then-here.json"))
    parser.add_argument("--date", type=date.fromisoformat, help="Israel date for a preview")
    args = parser.parse_args()
    try:
        editions, ads = load_calendar(json.loads(args.calendar.read_text(encoding="utf-8")), args.assets)
        now = datetime.now(ISRAEL)
        result = build(editions, args.date or now.date(), int(now.timestamp()))
        encoded = (json.dumps(result, ensure_ascii=False, separators=(",", ":")) + "\n").encode()
        if len(encoded) > 2048:
            raise ValueError("edition exceeds 2048 bytes")
        args.output.parent.mkdir(parents=True, exist_ok=True)
        if ads:
            folder = args.output.parent / "then-here-ads"
            folder.mkdir(exist_ok=True)
            for identity, bitmap in ads.items():
                write_atomically(folder / f"{identity:08x}.bin", bitmap)
        write_atomically(args.output, encoded)
    except (ValueError, TypeError, OSError) as exc:
        parser.exit(1, f"Then & Here: {exc}\n")


if __name__ == "__main__":
    main()
