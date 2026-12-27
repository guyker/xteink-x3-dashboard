"""Load the weather catalog and generate the firmware lookup (standard library only)."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FAMILIES = (
    "Clear", "MainlyClear", "PartlyCloudy", "Overcast", "Fog", "Drizzle", "Rain",
    "RainShowers", "Snow", "SnowGrains", "SnowShowers", "Thunderstorm",
)
SEVERITIES = ("Light", "Moderate", "Heavy")
HAIL = ("None", "Light", "Heavy")


def load_catalog():
    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError(f"Duplicate weather catalog key: {key}")
            result[key] = value
        return result

    raw = json.loads((ROOT / "weather_code_descriptions.json").read_text(encoding="utf-8"),
                     object_pairs_hook=unique)
    result = {}
    for key, entry in raw.items():
        code = int(key)
        if key != str(code) or not 0 <= code <= 255:
            raise ValueError(f"Invalid weather code: {key}")
        if entry.keys() - {"description", "family", "severity", "freezing", "hail", "surf_label"}:
            raise ValueError(f"Unknown weather catalog field for {code}")
        condition = {"severity": "Moderate", "freezing": False, "hail": "None", **entry}
        label = condition["description"]
        if (not label or not label.isascii() or not label.isprintable()
                or condition["family"] not in FAMILIES or condition["severity"] not in SEVERITIES
                or condition["hail"] not in HAIL or type(condition["freezing"]) is not bool):
            raise ValueError(f"Invalid weather catalog entry for {code}")
        if condition["family"] == "Thunderstorm" or "surf_label" in condition:
            short_label = condition.get("surf_label", "")
            if not (0 < len(short_label) < 16 and short_label.isascii()
                    and short_label.isprintable() and "|" not in short_label):
                raise ValueError(f"Invalid Surf label for weather code {code}")
        result[code] = condition
    if not result:
        raise ValueError("Empty weather catalog")
    return result


def generate_header():
    catalog = load_catalog()
    lines = ["// Generated from weather_code_descriptions.json. Do not edit.",
             "inline constexpr Condition CONDITIONS[] = {"]
    for code, c in sorted(catalog.items()):
        lines.append(f'    {{{code}, {json.dumps(c["description"])}, Family::{c["family"]}, '
                     f'Severity::{c["severity"]}, {str(c["freezing"]).lower()}, Hail::{c["hail"]}}},')
    lines.extend(["};", ""])
    target = ROOT / "src" / "weather_codes_generated.h"
    content = "\n".join(lines).encode("ascii")
    if not target.exists() or target.read_bytes() != content:
        target.write_bytes(content)


if __name__ == "__main__":
    generate_header()
