---
name: regenerate-assets
description: >-
  Regenerate the generated firmware headers (large_digits.h, sport_digits.h,
  hebrew_font.h, event_icons.h, weather_codes_generated.h) from their tools/
  generators. Use when changing glyph sizes or character sets, adding a
  Hebrew character or calendar event icon, editing weather code descriptions,
  or whenever someone is about to hand-edit one of those headers.
---

# Regenerate generated assets

These headers are build outputs. **Never edit them by hand**; change the
generator or its input, then regenerate.

| Header | Generator / input | Command (repo root) |
|---|---|---|
| `src/large_digits.h` | `tools/generate-large-digits.py`, Inter Bold | `python tools\generate-large-digits.py <Inter.ttf>` |
| `src/sport_digits.h` | same script | `python tools\generate-large-digits.py <Inter.ttf> --size 60 --chars "#%+-0123456789" --name SportDigits --output src/sport_digits.h` |
| `src/hebrew_font.h` | `tools/generate-hebrew-font.py`, Noto Sans Hebrew | `python tools\generate-hebrew-font.py <NotoSansHebrew.ttf>` |
| `src/hebrew_headline.h`, `hebrew_title.h`, `hebrew_small.h`, `hebrew_masthead.h` | same script; Noto Sans Hebrew, Frank Ruhl Libre for the masthead | see README "Then & Here" for the `--size`, `--weight`, `--name` and `--credit` of each |
| `src/event_icons.h` | `tools/generate-event-icons.py`, monochrome Noto Emoji | `python tools\generate-event-icons.py <NotoEmoji.ttf>` |
| `src/weather_codes_generated.h` (git-ignored) | `tools/weather_codes.py` from `weather_code_descriptions.json` | runs automatically as a PlatformIO pre-script; or `python tools\weather_codes.py` |

- The font generators use Pillow 13.0.0 (`python -m pip install Pillow==13.0.0`,
  Python 3.11+). The fonts aren't in
  the repo. Download the OFL fonts from google/fonts (`ofl/inter`,
  `ofl/notosanshebrew`, `ofl/frankruhllibre`, `ofl/notoemoji`); their licenses are in `fonts/`. Keep
  downloaded fonts out of the repository.
- `ICONS` in `generate-event-icons.py` must keep the order of `Calendar::Icon`
  in `src/calendar_events.h`. Add to both in the same position. Flags and
  matzah are drawn in code (`None` code point).
- Hebrew letters sit at single-byte codes 0x80–0x9C, matching
  `src/hebrew_text.h`. Changing the mapping means changing both files and
  `tests/hebrew_text_test.cpp`.
- `weather_code_descriptions.json` is also read directly by
  `tools/surf_digest.py`. Run `python tests\surf_digest_test.py` and
  `tests/weather_codes_test.cpp` after editing it.

## After regenerating

1. Check the diff is limited to the intended glyphs and the size is sensible
   (digits about 3 KB for Sport, icons about 11 KB, Hebrew about 2 KB). Flash
   is ample, but these headers end up in the 2 MB app slot.
2. Build with `pio run -e x3` and check the "Flash:" usage line. Run the host
   tests.
3. Glyph appearance on the panel can't be verified without hardware. Say so.
