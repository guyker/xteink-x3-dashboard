"""Publish the day's Gazette: a curated Hebrew front page plus Hebrew Wikipedia's
date page, Knesset laws published on this date and a public-domain photo."""

import argparse
from datetime import date, datetime, time, timedelta
import json
from pathlib import Path
import re
import sys
import urllib.parse
import urllib.request
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parent
ISRAEL = ZoneInfo("Asia/Jerusalem")
PAPERS = {"dav": "דבר", "hrt": "חרות", "haretz": "הארץ", "mar": "מעריב"}
MONTHS = ["ינואר", "פברואר", "מרץ", "אפריל", "מאי", "יוני", "יולי", "אוגוסט", "ספטמבר",
          "אוקטובר", "נובמבר", "דצמבר"]
DRAWABLE = re.compile(r"[א-ת׳״ 0-9():.',-]+")
# ThenHere::* in src/then_here.h (characters; the device buffers hold two bytes each).
HEADLINE_CHARS, SUMMARY_CHARS, DAY_CHARS = 64, 210, 15
WIKI_LEAD_CHARS, WIKI_ROW_CHARS, LAW_LEAD_CHARS, LAW_ROW_CHARS = 120, 90, 80, 64
CAPTION_CHARS, CREDIT_CHARS, ROWS = 120, 40, 3
PHOTO_BYTES = 384 // 8 * 232
MAX_DIGEST_BYTES = 6144
STATE_VERSION = 1
WIKI_API = "https://he.wikipedia.org/w/api.php"
LAW_SOURCE = "https://knesset.gov.il/OdataV4/ParliamentInfo/KNS_IsraelLaw"
LAW_COLUMNS = ("Id", "Name", "KnessetNum", "PublicationDate", "IsBasicLaw", "LawValidityDesc")
LAWS_API = LAW_SOURCE + "?$select=" + ",".join(LAW_COLUMNS)
LAW_SNAPSHOT = ROOT / "then_here_laws.json"
ISRAELI = ("ישראל", "ירושלים", "תל אביב", "חיפה", "קיבוץ", "מושב", "הכנסת", "ציונ", "צה״ל",
           "עלייה", "העלייה", "היישוב", "ארץ ישראל", "המנדט", "הגנה", "פלמ״ח", "יהוד", "עברי")


def text(value, limit=HEADLINE_CHARS):
    if (not isinstance(value, str) or not 1 <= len(value) <= limit or
            value != " ".join(value.split()) or not DRAWABLE.fullmatch(value) or
            not re.search("[א-ת]", value) or any(len(word) > 13 for word in value.split())):
        raise ValueError("unsupported Hebrew text or length")
    return value


def photo_id(data):
    result = 2166136261
    for byte in data:
        result = ((result ^ byte) * 16777619) & 0xFFFFFFFF
    return result


def fetch(url, attempts=3):
    request = urllib.request.Request(url, headers={"User-Agent": "xteink-x3-dashboard/1.0"})
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                return response.read()
        except OSError:
            if attempt + 1 == attempts:
                raise
    raise OSError("unreachable")


def hebrew_day(day):
    return f"{day.day} ב{MONTHS[day.month - 1]}"


def clean(value):
    """Wikitext or a law name to device-drawable Hebrew, or None."""
    value = re.sub(r"<ref[^>]*/>|<ref[^>]*>.*?</ref>|<!--.*?-->", "", value, flags=re.S)
    value = re.sub(r"<[^>]+>", "", value)
    for _ in range(3):
        value = re.sub(r"\{\{[^{}]*\}\}", "", value)
    value = re.sub(r"\[\[(?:[^|\]]*\|)?([^\]]*)\]\]", r"\1", value)
    value = value.replace("'''", "").replace("''", "")
    value = re.sub(r'(?<=[א-ת])"(?=[א-ת])', "״", value)
    value = re.sub(r"(?<=[א-ת])'(?=[א-ת ,.)]|$)", "׳", value)
    value = value.translate(str.maketrans({"–": "-", "—": "-", "־": "-", ";": ",", "\"": None,
                                           "“": None, "”": None, "„": None}))
    value = " ".join(value.split()).strip(" ,-:")
    return value if value and DRAWABLE.fullmatch(value) and re.search("[א-ת]", value) else None


def shorten(value, limit):
    """Cuts at a comma, else a word, so the text fits `limit` characters."""
    if len(value) <= limit:
        return value
    cut = value[:limit + 1]
    comma = cut.rfind(",")
    if comma >= limit // 2:
        return cut[:comma].rstrip()
    space = value[:limit - 3].rfind(" ")
    return value[:space].rstrip(" ,-") + "..." if space > 0 else value[:limit - 3] + "..."


def drawable(value, limit):
    try:
        return text(shorten(value, limit), limit)
    except ValueError:
        return None


def anniversary(years):
    if years <= 0:
        return 0
    return 6 if years % 100 == 0 else 5 if years % 50 == 0 else 4 if years % 25 == 0 else (
        2 if years % 10 == 0 else 0)


def wiki_items(wikitext):
    """(year, kind, text) rows from the events, births and deaths sections."""
    kinds = {"אירועים היסטוריים ביום זה": "event", "נולדו": "born", "נפטרו": "died"}
    kind, items = None, []
    for line in wikitext.splitlines():
        heading = re.fullmatch(r"\s*==\s*(.*?)\s*==\s*", line)
        if heading:
            kind = kinds.get(heading.group(1))
            continue
        row = re.fullmatch(r"\*\s*\[\[(\d{3,4})\]\]\s*[-–—]?\s*(.+)", line.strip())
        if not kind or not row:
            continue
        body = row.group(2)
        if kind != "event":
            body = re.sub(r"\s*\((?:נפטר|נפטרה|נולד|נולדה)[^()]*\)\s*$", "", body)
            body = ("הולדת " if kind == "born" else "פטירת ") + body
        value = clean(body)
        if value:
            items.append((int(row.group(1)), kind, value))
    return items


def wiki_score(year, kind, value, today):
    israeli = any(word in value for word in ISRAELI)
    return (anniversary(today.year - year) + 4 * israeli - (kind != "event" and not israeli) -
            2 * (year < 1800))


def wiki_section(wikitext, revision, today):
    """Keys for the Wikipedia section, or {} when nothing drawable is left."""
    ranked = []
    for year, kind, value in wiki_items(wikitext):
        if year >= today.year:
            continue
        score = wiki_score(year, kind, value, today)
        ranked.append((-score, kind != "event", -year, year, value))
    ranked.sort()
    result, rows = {}, []
    for score, person, _, year, value in ranked:
        if not result:
            lead = drawable(value, WIKI_LEAD_CHARS)
            if lead:
                result = {"w0_y": year, "w0": lead, "w_score": -score}
            continue
        row = drawable(value, WIKI_ROW_CHARS)
        if row:
            rows.append((person, score, -year, year, row))
    # The rows beneath the lead prefer events over births and deaths.
    chosen = sorted(rows)[:ROWS]
    for i, (_, _, _, year, row) in enumerate(sorted(chosen, key=lambda item: item[3]), 1):
        result.update({f"w{i}_y": year, f"w{i}": row})
    if result and revision:
        result["w_rev"] = int(revision)
    return result


def law_name(name):
    name = re.sub(r",?\s*(?:ה?תש[א-ת\"״']*\s*[-–]\s*)?\d{4}\s*$", "", name or "")
    return clean(name)


def law_section(laws, today):
    """Keys for the laws published in the Official Gazette on this date."""
    matches = []
    for law in laws:
        published = str(law.get("PublicationDate") or "")[:10]
        try:
            issued = date.fromisoformat(published)
        except ValueError:
            continue
        name = law_name(law.get("Name"))
        if (issued.month, issued.day) != (today.month, today.day) or issued >= today or not name:
            continue
        basic = bool(law.get("IsBasicLaw"))
        valid = law.get("LawValidityDesc") == "תקף"
        score = anniversary(today.year - issued.year) + 4 * basic + valid
        matches.append((-score, issued.year, int(law.get("Id") or 0), name,
                        int(law.get("KnessetNum") or 0), score))
    matches.sort()
    result, rows = {}, []
    for _, year, _, name, knesset, score in matches:
        if not result:
            lead = drawable(name, LAW_LEAD_CHARS)
            if lead and 0 <= knesset <= 40:
                result = {"k0_y": year, "k0": lead, "k0_n": knesset, "k_score": score}
            continue
        row = drawable(name, LAW_ROW_CHARS)
        if row and len(rows) < ROWS:
            rows.append((year, row))
    for i, (year, row) in enumerate(sorted(rows), 1):
        result.update({f"k{i}_y": year, f"k{i}": row})
    return result


def load_calendar(entries, assets):
    if not isinstance(entries, list):
        raise ValueError("calendar must be a list")
    seen = set()
    editions, photos = [], {}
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
        # Firmware before the Gazette showed these; newer firmware ignores them.
        value.update((f"more{i}", text(item)) for i, item in enumerate(extra, 1))
        if "photo" in entry:
            photo = entry["photo"]
            if (not isinstance(photo, dict) or
                    not re.fullmatch(r"[a-z0-9-]+\.bin", photo.get("file", "")) or
                    not all(isinstance(photo.get(key), str) and photo[key].strip()
                            for key in ("source", "license"))):
                raise ValueError("photo needs a safe file name, source and license")
            bitmap = (assets / photo["file"]).read_bytes()
            identity = photo_id(bitmap)
            if (len(bitmap) != PHOTO_BYTES or not identity or
                    (identity in photos and photos[identity] != bitmap)):
                raise ValueError("invalid photo bitmap or ID collision")
            photos[identity] = bitmap
            value.update(photo=identity, p_cap=text(photo["caption"], CAPTION_CHARS),
                         p_credit=text(photo["credit"], CREDIT_CHARS))
        editions.append((issued, value))
    return editions, photos


def build(editions, today, generated, wiki=None, laws=None):
    """The digest for the Israel date `today`; wiki and laws are section keys."""
    tomorrow = today + timedelta(days=1)
    result = {"v": 1, "generated": generated, "edition": 0,
              "from": int(datetime.combine(today, time.min, ISRAEL).timestamp()),
              "until": int(datetime.combine(tomorrow, time.min, ISRAEL).timestamp()),
              "day": text(hebrew_day(today), DAY_CHARS)}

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
    scores = {}
    if selected:
        issued, value = min(selected, key=lambda row: (-row[0].toordinal(), row[1]["source"]))
        result.update(value, fallback=int((issued.month, issued.day) != (today.month, today.day)))
        scores["n"] = 5 + anniversary(today.year - issued.year)
        if "photo" in value:
            scores["p"] = 4
    for code, keys, score in (("w", wiki or {}, "w_score"), ("k", laws or {}, "k_score")):
        if keys:
            result.update((key, item) for key, item in keys.items() if key != score)
            scores[code] = keys.get(score, 0) + (2 if code == "w" else 0)
    result["order"] = "".join(sorted(scores, key=lambda code: (-scores[code], "nwkp".index(code))))
    return result


def wiki_url(today):
    return WIKI_API + "?" + urllib.parse.urlencode({
        "action": "parse", "page": hebrew_day(today), "prop": "wikitext|revid",
        "format": "json", "formatversion": "2"})


def fetch_wiki(today):
    page = json.loads(fetch(wiki_url(today)))["parse"]
    return wiki_section(page["wikitext"], page.get("revid"), today)


def fetch_law_rows():
    url, laws = LAWS_API, []
    for _ in range(60):
        page = json.loads(fetch(url))
        laws += page["value"]
        url = page.get("@odata.nextLink")
        if not url:
            return laws
    raise ValueError("too many law pages")


def fetch_laws(today):
    return law_section(fetch_law_rows(), today)


def encode_law_snapshot(laws, as_of):
    rows = sorted((law for law in laws if law["PublicationDate"]), key=lambda law: law["Id"])
    if not rows:
        raise ValueError("no published laws in the source")
    header = {"source": LAW_SOURCE, "as_of": as_of.isoformat(), "columns": LAW_COLUMNS}
    encoded = ",\n".join(json.dumps([law[col] for col in LAW_COLUMNS], ensure_ascii=False)
                         for law in rows)
    return (json.dumps(header)[:-1] + ',\n"rows": [\n' + encoded + "\n]}\n").encode()


def with_law_snapshot(found, today, path):
    """Keep live results (including an empty day); use the snapshot only on failure."""
    if "laws" in found:
        return found["laws"]
    try:
        snapshot = json.loads(path.read_text(encoding="utf-8"))
        if snapshot["source"] != LAW_SOURCE or tuple(snapshot["columns"]) != LAW_COLUMNS:
            raise ValueError("unexpected source or columns")
        as_of = date.fromisoformat(snapshot["as_of"])
        laws = law_section((dict(zip(LAW_COLUMNS, row, strict=True))
                           for row in snapshot["rows"]), today)
        if laws:
            laws["k_snapshot"] = as_of.isoformat()
            print(f"Then & Here: using Knesset snapshot from {as_of}", file=sys.stderr)
        return laws
    except (OSError, ValueError, KeyError, TypeError) as exc:
        print(f"Then & Here: Knesset snapshot unavailable: {exc}", file=sys.stderr)
        return {}


def sections(state, today, fetchers):
    """Reuses today's cached sections and fetches the rest; failures stay out."""
    day = today.isoformat()
    cached = state.get("sections", {}) if state.get("v") == STATE_VERSION and \
        state.get("day") == day else {}
    found = {}
    for name, fetcher in fetchers.items():
        if isinstance(cached.get(name), dict):
            found[name] = cached[name]
            continue
        try:
            found[name] = fetcher(today)
        except (OSError, ValueError, KeyError, TypeError) as exc:
            print(f"Then & Here: {name} unavailable: {exc}", file=sys.stderr)
    return found, {"v": STATE_VERSION, "day": day, "sections": found}


def write_atomically(path, data):
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_bytes(data)
    temporary.replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--calendar", type=Path, default=ROOT / "then_here_calendar.json")
    parser.add_argument("--assets", type=Path, default=ROOT / "then_here_photos")
    parser.add_argument("--output", type=Path, default=Path("site/then-here.json"))
    parser.add_argument("--state", type=Path, help="default: then-here-state.json next to the output")
    parser.add_argument("--date", type=date.fromisoformat, help="Israel date for a preview")
    parser.add_argument("--offline", action="store_true", help="skip Wikipedia and the Knesset")
    parser.add_argument("--write-law-snapshot", type=Path,
                        help="download law metadata to this file instead of publishing a digest")
    args = parser.parse_args()
    state_path = args.state or args.output.parent / "then-here-state.json"
    try:
        now = datetime.now(ISRAEL)
        if args.write_law_snapshot:
            write_atomically(args.write_law_snapshot, encode_law_snapshot(fetch_law_rows(), now.date()))
            return
        editions, photos = load_calendar(
            json.loads(args.calendar.read_text(encoding="utf-8")), args.assets)
        today = args.date or now.date()
        try:
            state = json.loads(state_path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            state = {}
        fetchers = {} if args.offline else {"wiki": fetch_wiki, "laws": fetch_laws}
        found, state = sections(state if isinstance(state, dict) else {}, today, fetchers)
        laws = with_law_snapshot(found, today, LAW_SNAPSHOT) if fetchers else {}
        result = build(editions, today, int(now.timestamp()), found.get("wiki"), laws)
        encoded = (json.dumps(result, ensure_ascii=False, separators=(",", ":")) + "\n").encode()
        if len(encoded) > MAX_DIGEST_BYTES:
            raise ValueError(f"edition exceeds {MAX_DIGEST_BYTES} bytes")
        args.output.parent.mkdir(parents=True, exist_ok=True)
        if photos:
            folder = args.output.parent / "then-here-photos"
            folder.mkdir(exist_ok=True)
            for identity, bitmap in photos.items():
                write_atomically(folder / f"{identity:08x}.bin", bitmap)
        write_atomically(args.output, encoded)
        if fetchers:
            state_path.parent.mkdir(parents=True, exist_ok=True)
            write_atomically(state_path, (json.dumps(state, ensure_ascii=False) + "\n").encode())
        print(encoded.decode())
    except (ValueError, TypeError, OSError, KeyError) as exc:
        parser.exit(1, f"Then & Here: {exc}\n")


if __name__ == "__main__":
    main()
