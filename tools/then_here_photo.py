"""Convert a photo into the Gazette's 384x232 one-bit bitmap (local tool, Pillow).

The output is MSB-first rows with 1 = black, the layout ThenHereView draws; its
FNV-1a hash is the photo id the digest publishes. Only use public-domain or
suitably licensed photos and record the source and license in
then_here_calendar.json.

    python tools/then_here_photo.py photo.jpg tools/then_here_photos/name.bin [--focus 0.5,0.4]
"""

import argparse
from pathlib import Path

from PIL import Image, ImageOps

WIDTH, HEIGHT = 384, 232


def convert(source, focus=(0.5, 0.5), contrast=2.0):
    image = ImageOps.exif_transpose(Image.open(source)).convert("L")
    image = ImageOps.fit(image, (WIDTH, HEIGHT), Image.Resampling.LANCZOS, centering=focus)
    image = ImageOps.autocontrast(image, cutoff=contrast)
    # Pillow's "1" mode is 1 = white; the device draws set bits in black.
    dithered = ImageOps.invert(image).convert("1", dither=Image.Dither.FLOYDSTEINBERG)
    return dithered.tobytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--focus", default="0.5,0.5", help="crop centre as x,y fractions")
    parser.add_argument("--preview", type=Path, help="also save a PNG of the result")
    args = parser.parse_args()
    focus = tuple(float(value) for value in args.focus.split(","))
    data = convert(args.source, focus)
    if len(data) != WIDTH // 8 * HEIGHT:
        parser.error("unexpected bitmap size")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    if args.preview:
        ImageOps.invert(Image.frombytes("1", (WIDTH, HEIGHT), data).convert("L")).save(args.preview)
    identity = 2166136261
    for byte in data:
        identity = ((identity ^ byte) * 16777619) & 0xFFFFFFFF
    print(f"{args.output}: {len(data)} bytes, id {identity:08x}")


if __name__ == "__main__":
    main()
