"""The game's Steam library art (banner and logo) for the console's launch screen.

Steam keeps it in its own cache (appcache/librarycache/250900/, in a hashed
subfolder in newer clients); when it is not there it comes from Steam's CDN,
the address the library itself loads it from. It is copied into the build
folder and given to the build (build_all.py --steam-art), which turns it into
the launch screen's pictures; nothing of it ships with this program.
"""
from __future__ import annotations

import shutil
import urllib.request
from pathlib import Path

APPID = "250900"
FILES = ("library_hero.jpg", "logo.png")
CDN = "https://shared.cloudflare.steamstatic.com/store_item_assets/steam/apps/%s/%s"
MAX_BYTES = 8 << 20


def in_cache(roots: list[Path]) -> dict[str, Path]:
    """Each file the Steam installs' library cache has, newest first."""
    found: dict[str, Path] = {}
    for root in roots:
        cache = root / "appcache" / "librarycache" / APPID
        if not cache.is_dir():
            continue
        for name in FILES:
            if name in found:
                continue
            hits = [p for p in [cache / name, *cache.glob("*/" + name)] if p.is_file() and p.stat().st_size]
            if hits:
                found[name] = max(hits, key=lambda p: p.stat().st_mtime)
    return found


def download(name: str, dest: Path, opener=urllib.request.urlopen) -> bool:
    try:
        with opener(CDN % (APPID, name), timeout=20) as r:
            data = r.read(MAX_BYTES + 1)
    except OSError:
        return False
    if not data or len(data) > MAX_BYTES:
        return False
    dest.write_bytes(data)
    return True


def gather(folder: Path, roots: list[Path], opener=urllib.request.urlopen) -> Path | None:
    """<folder>/steam-art with what could be found; None when nothing was."""
    out = folder / "steam-art"
    out.mkdir(parents=True, exist_ok=True)
    cached = in_cache(roots)
    got = 0
    for name in FILES:
        dest = out / name
        if name in cached:
            shutil.copyfile(cached[name], dest)
            got += 1
        elif download(name, dest, opener) or dest.is_file():
            got += 1
    return out if got else None
