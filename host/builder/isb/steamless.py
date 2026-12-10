"""Steamless, downloaded only when the person using the program asks for it.

Steamless (https://github.com/atom0s/Steamless) is atom0s's tool for removing
the SteamStub DRM wrapper; it is not part of this program nor of its Docker
image. After the person accepts the notice (texts: steamless.confirm), its
release zip is downloaded from GitHub into <folder>/steamless/, checked against
the pinned hash, and mounted into the build container, where build_all.py runs
it on a copy of Steam's isaac-ng.exe (steamless_unpack.py)."""
from __future__ import annotations

import hashlib
import urllib.request
from pathlib import Path

import steamless_unpack as su

from . import VERSION as BUILDER_VERSION

VERSION, URL, PAGE, LICENSE, LICENSE_URL = su.VERSION, su.URL, su.PAGE, su.LICENSE, su.LICENSE_URL


def zip_path(folder: Path) -> Path:
    return folder / "steamless" / su.ZIP_NAME


def ready(folder: Path) -> Path | None:
    """The zip, when it is already downloaded and intact."""
    p = zip_path(folder)
    return p if p.is_file() and su.check_zip(p) is None else None


def download(folder: Path, progress=None, opener=urllib.request.urlopen) -> Path:
    """Fetches the pinned release (about 600 KB) and checks it. Raises OSError,
    or ValueError when what arrived is not that release."""
    have = ready(folder)
    if have:
        return have
    dest = zip_path(folder)
    dest.parent.mkdir(parents=True, exist_ok=True)
    req = urllib.request.Request(URL, headers={"User-Agent": "isaac-switch-builder/%s" % BUILDER_VERSION})
    h = hashlib.sha256()
    part = dest.with_name(dest.name + ".part")
    done = 0
    with opener(req, timeout=60) as r, open(part, "wb") as f:
        while True:
            block = r.read(1 << 16)
            if not block:
                break
            if done + len(block) > 8 * su.ZIP_SIZE:
                raise ValueError("the download is far larger than Steamless")
            f.write(block)
            h.update(block)
            done += len(block)
            if progress:
                progress(min(1.0, done / su.ZIP_SIZE))
    if h.hexdigest() != su.ZIP_SHA256:
        part.unlink(missing_ok=True)
        raise ValueError("sha256 %s, expected %s" % (h.hexdigest(), su.ZIP_SHA256))
    part.replace(dest)
    return dest
