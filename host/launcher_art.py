#!/usr/bin/env python3
"""The launch screen's banner and logo, from the player's own Steam library art.

Steam keeps each game's library art in its cache (appcache/librarycache/250900/:
library_hero.jpg and logo.png) or serves it from its CDN; the builder copies it
from there into the build, so the art never ships with this project. This turns
it into the raw pictures native_launcher.c draws without an image decoder:

    hero.rgba        the banner, cut to the screen's width and the hero's height
    hero-blur.rgba   the same, blurred and dark, behind the play bar
    logo.rgba        the logo, scaled to fit its box

Each file is "ILA1", the width and height as little-endian u32, then RGBA rows
with straight alpha. Sizes match native_launcher.h (ISAAC_LAUNCHER_HERO_*).

    python3 launcher_art.py <folder with library_hero.jpg and logo.png> <out>
"""
import argparse
import struct
import sys
from pathlib import Path

W, HERO_H = 1280, 300                  # ISAAC_LAUNCHER_W, ISAAC_LAUNCHER_HERO_H
BLUR_H = 120                            # the play bar's strip, below the hero
LOGO_MAX_W, LOGO_MAX_H = 600, 150       # ISAAC_LAUNCHER_LOGO_MAX_*
HERO_NAME, LOGO_NAME = "library_hero.jpg", "logo.png"


def raw(img) -> bytes:
    img = img.convert("RGBA")
    return b"ILA1" + struct.pack("<II", *img.size) + img.tobytes()


def convert(src: Path, out: Path) -> list[str]:
    from PIL import Image, ImageFilter

    out.mkdir(parents=True, exist_ok=True)
    made = []
    hero_file = src / HERO_NAME
    if hero_file.is_file():
        hero = Image.open(hero_file).convert("RGB")
        scale = W / hero.width
        full = hero.resize((W, round(hero.height * scale)), Image.LANCZOS)
        # Steam pins the banner to the top and lets the page cut its foot.
        top = full.crop((0, 0, W, min(HERO_H, full.height)))
        if top.height < HERO_H:
            pad = Image.new("RGB", (W, HERO_H))
            pad.paste(top, (0, 0))
            top = pad
        (out / "hero.rgba").write_bytes(raw(top))
        made.append("hero.rgba")
        # What lies under the cut, blurred: the play bar and the page fade over it.
        foot = full.crop((0, max(0, min(HERO_H, full.height) - 40), W, full.height))
        foot = foot.resize((W, BLUR_H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(28))
        (out / "hero-blur.rgba").write_bytes(raw(foot))
        made.append("hero-blur.rgba")
    logo_file = src / LOGO_NAME
    if logo_file.is_file():
        logo = Image.open(logo_file).convert("RGBA")
        k = min(LOGO_MAX_W / logo.width, LOGO_MAX_H / logo.height, 1.0)
        logo = logo.resize((round(logo.width * k), round(logo.height * k)), Image.LANCZOS)
        (out / "logo.rgba").write_bytes(raw(logo))
        made.append("logo.rgba")
    return made


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src", type=Path)
    ap.add_argument("out", type=Path)
    args = ap.parse_args()
    made = convert(args.src, args.out)
    print("launcher art: %s" % (", ".join(made) or "none found in %s" % args.src))
    return 0


if __name__ == "__main__":
    sys.exit(main())
