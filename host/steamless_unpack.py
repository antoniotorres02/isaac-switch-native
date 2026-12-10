"""Steam's isaac-ng.exe to the executable the build reads, with Steamless.

Steamless (https://github.com/atom0s/Steamless, by atom0s, CC BY-NC-ND 4.0) is
a third-party tool that removes the SteamStub wrapper Steam puts on games. This
project does not ship it: the builder program downloads the release below from
GitHub only when the person using it asks for it and accepts the notice, and
mounts that zip into the container. Here it is checked against its pinned hash,
unpacked into a temporary folder and run under Mono on a copy of the game's
executable. The game folder is mounted read-only and is never written.

Steamless writes isaac-ng.exe.unpacked.exe. Under Mono a few bytes of three
section names come out different from Windows (char-array marshalling), so the
eight name bytes of every section are copied back from the original headers.
Nothing else is touched: every section's contents must already equal Steam's
(this game's code section is not encrypted), and the result must hash to the
version's pe.sha256 in versions/, or nothing is written.

Standard library only: the builder program imports the constants.
"""
from __future__ import annotations

import hashlib
import os
import shutil
import struct
import subprocess
import tempfile
import zipfile
from pathlib import Path

import versions

VERSION = "3.1.0.5"
URL = "https://github.com/atom0s/Steamless/releases/download/v3.1.0.5/Steamless.v3.1.0.5.-.by.atom0s.zip"
ZIP_NAME = "Steamless.v3.1.0.5.-.by.atom0s.zip"
ZIP_SHA256 = "e3e2d22e098ff3fb359b2876aa2bed9596f0501e6ff588cbffae90a76d2dc4f5"
ZIP_SIZE = 610646
PAGE = "https://github.com/atom0s/Steamless"
LICENSE = "CC BY-NC-ND 4.0"
LICENSE_URL = "https://creativecommons.org/licenses/by-nc-nd/4.0/"
CLI = "Steamless.CLI.exe"


class UnpackFailed(Exception):
    pass


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def check_zip(path: Path) -> str | None:
    """None when path is the pinned Steamless release, else what is wrong."""
    if not path.is_file():
        return "Steamless was not found at %s." % path
    got = sha256_bytes(path.read_bytes())
    if got != ZIP_SHA256:
        return ("%s is not Steamless v%s as published on GitHub (sha256 %s, expected %s). Download it again "
                "from the builder." % (path, VERSION, got, ZIP_SHA256))
    return None


def sections(data: bytes) -> list[tuple[int, int, int, int]]:
    """(header offset, virtual address, raw offset, raw size) of each section."""
    try:
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[pe:pe + 4] != b"PE\0\0":
            raise UnpackFailed("not a PE file")
        count, = struct.unpack_from("<H", data, pe + 6)
        optional, = struct.unpack_from("<H", data, pe + 20)
        table = pe + 24 + optional
        out = []
        for i in range(count):
            at = table + 40 * i
            vaddr, raw_size, raw_at = struct.unpack_from("<III", data, at + 12)
            out.append((at, vaddr, raw_at, raw_size))
        return out
    except struct.error as e:
        raise UnpackFailed("the PE headers are cut short") from e


def canonical(packed: bytes, unpacked: bytes) -> bytes:
    """Steamless's output with the section names copied back from Steam's file,
    after checking that every section it kept holds exactly Steam's bytes."""
    original = {va: (at, raw_at, raw_size) for at, va, raw_at, raw_size in sections(packed)}
    data = bytearray(unpacked)
    for at, va, raw_at, raw_size in sections(unpacked):
        if va not in original:      # it only ever removes .bind
            raise UnpackFailed("Steamless's output has a section Steam's file does not (0x%x)" % va)
        o_at, o_raw_at, o_raw_size = original[va]
        if unpacked[raw_at:raw_at + raw_size] != packed[o_raw_at:o_raw_at + o_raw_size]:
            raise UnpackFailed("a section differs from Steam's file (0x%x): not this game's known layout" % va)
        data[at:at + 8] = packed[o_at:o_at + 8]
    return bytes(data)


def run_steamless(zip_path: Path, packed: bytes, scratch: Path, log=print) -> bytes:
    tool = scratch / "steamless"
    with zipfile.ZipFile(zip_path) as z:
        for name in z.namelist():
            target = (tool / name).resolve()
            if not target.is_relative_to(tool.resolve()):
                raise UnpackFailed("the Steamless zip has a path outside its folder: %s" % name)
        z.extractall(tool)
    if not (tool / CLI).is_file():
        raise UnpackFailed("the Steamless zip has no %s" % CLI)
    game = scratch / "game"
    game.mkdir()
    (game / "isaac-ng.exe").write_bytes(packed)
    mono = shutil.which("mono")
    if not mono:
        raise UnpackFailed("Mono is not in this image: it is too old for Steamless. Update the builder.")
    env = dict(os.environ, MONO_PATH=str(tool / "Plugins"))
    proc = subprocess.run([mono, str(tool / CLI), "--quiet", "isaac-ng.exe"], cwd=game, env=env,
                          stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace", timeout=600)
    for line in proc.stdout.splitlines():
        if line.strip():
            log("steamless: " + line.rstrip())
    out = game / "isaac-ng.exe.unpacked.exe"
    if proc.returncode != 0 or not out.is_file():
        raise UnpackFailed("Steamless could not unpack the executable (exit %d)" % proc.returncode)
    return out.read_bytes()


def unpack(zip_path: Path, packed_exe: Path, out_exe: Path, root: Path | None = None, log=print) -> versions.Version:
    """Writes out_exe from Steam's packed_exe, or raises UnpackFailed. Does
    nothing when out_exe is already the executable of that version."""
    problem = check_zip(zip_path)
    if problem:
        raise UnpackFailed(problem)
    packed = packed_exe.read_bytes()
    v = versions.by_steam_exe_sha256(sha256_bytes(packed), root)
    if v is None:
        raise UnpackFailed("%s is not a Steam executable this builder knows (sha256 %s). If Steam updated the "
                           "game, a newer builder is needed." % (packed_exe, sha256_bytes(packed)))
    if not v.supported:
        raise UnpackFailed("%s is the executable of v%s, which this builder no longer supports: update the "
                           "game in Steam." % (packed_exe, v.name))
    if out_exe.is_file() and sha256_bytes(out_exe.read_bytes()) == v.pe_sha256:
        return v
    with tempfile.TemporaryDirectory(prefix="steamless-", dir=out_exe.parent if out_exe.parent.is_dir() else None) as d:
        data = canonical(packed, run_steamless(zip_path, packed, Path(d), log))
    got = sha256_bytes(data)
    if got != v.pe_sha256:
        raise UnpackFailed("Steamless's result is not the executable this build needs (sha256 %s, expected %s)."
                           % (got, v.pe_sha256))
    out_exe.parent.mkdir(parents=True, exist_ok=True)
    tmp = out_exe.with_name(out_exe.name + ".part")
    tmp.write_bytes(data)
    os.replace(tmp, out_exe)
    return v


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("zip", type=Path, help="the Steamless release zip")
    ap.add_argument("packed", type=Path, help="Steam's isaac-ng.exe (only read)")
    ap.add_argument("out", type=Path, help="where to write the executable without the DRM")
    a = ap.parse_args()
    try:
        print("v%s: %s" % (unpack(a.zip, a.packed, a.out).name, a.out))
    except UnpackFailed as e:
        raise SystemExit(str(e))
