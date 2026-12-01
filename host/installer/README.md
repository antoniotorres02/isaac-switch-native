# Installer: the game as a title on the HOME menu

`build_all.py --format nsp` (the default, and what the Builder uses) does not
put the NRO on the SD card. It puts there an installer NRO and the game as a
*payload*; the installer, run once on the console, installs the game as a
normal title, with its own icon on the HOME menu.

```
sd-card/switch/isaac-recomp-installer.nro
sd-card/switch/isaac-recomp/install/program.nca   the game: NSO + RomFS with the game's files
sd-card/switch/isaac-recomp/install/control.nca   name, icon, NACP
sd-card/switch/isaac-recomp/install/install.txt
```

## Why the console finishes it

An installable NCA has its 0xC00-byte header encrypted with the console's
*header key*, which cannot ship with the Builder. Nothing else needs a key:
the sections are stored in plaintext (encryption type 1, which FS reads like
any other), so `payload.py` writes both NCAs complete — PFS0/IVFC hash trees,
superblocks, every header field — and leaves only that encryption.

On the console, `source/switch_crypto.c` derives the header key the way FS does
at boot (Atmosphère's `SetUpKekAccessKeys`/`GenerateNcaKey`: `spl` seals a kek
from a public source and unwraps the encrypted key with it).
`source/nca_install.c` encrypts the headers, streams both NCAs into ncm
placeholders while hashing them, then builds the meta NCA (a PFS0 holding the
cnmt with each NCA's SHA-256). `source/main.c` registers the three, writes the
content meta record and pushes the application record to ns.

Content ids are the first half of each NCA's *plaintext* SHA-256, computed by
`payload.py`: ncm needs the id before the console has hashed the encrypted NCA,
and a different build always gives a different id. The cnmt carries the real
hashes.

## Layout once installed

| What | Where |
|---|---|
| The game's files | the title's RomFS, `romfs:/guest/` |
| Mods | `sdmc:/switch/isaac-recomp/mods/<mod>/` (with its `metadata.xml`) |
| Saves | `sdmc:/switch/isaac-recomp/saves/`, as with the NRO |
| settings.ini, logs | `sdmc:/switch/isaac-recomp/` |

`native_switch.c` tells the two apart with `envIsNso()`. The NRO keeps reading
`guest/` and `guest/mods/` from the SD card.

Title id `0500B15AAC000000`, version 0. Installing again replaces the earlier
install, including its contents. To uninstall, use System Settings → Data
Management, as with any title.

## Requirements and limits

- **Sigpatches.** The NCAs carry no Nintendo signatures (hactool reports
  `Fixed-Key Signature (FAIL)` and `NPDM Signature (FAIL)`, by design). Atmosphère
  runs them only with sigpatches, as it does any homebrew NSP.
- The NPDM is nx-hbloader's `hbl.json` (the process the NRO was tested in) with
  this title's id and `application_type` 1.
- No logo section in the program NCA (hacBrewPack's `--nologo` case).
- Free space: the payload and the install both live on the SD card (about
  2 × 1.1 GB during the install). X deletes the payload afterwards.

## Checks

`tools/test_switch_installer.py` builds a fake game, runs `payload.py` in the
builder image, finishes the NCAs with `nca_install.c` against OpenSSL and a
made-up header key, and has hactool (devkitA64 image) verify them: every hash
level GOOD, RomFS/ExeFS byte for byte, cnmt hashes and the ncm record.
`build.py` builds the NRO with `-Wall -Wextra -Werror`.

Status (2026-12-01): **tested on a console** (Atmosphère with sigpatches, Sphaira
in Application mode). With the v1.9.7.20 build the installer derived the header
key, installed the three NCAs and pushed the application record; the title showed
on the HOME menu, its launcher found the 22 game files in the RomFS, and a run
reached Basement I and closed cleanly with HOME → Close (`end: PASS`, graphics and
audio PASS). The first attempt failed at the last step (`ns record 0xe401`,
kernel InvalidHandle): from 3.0.0 on, `IApplicationManagerInterface` has to be
requested with `nsGetApplicationManagerInterface`; fixed in `main.c`. A second
install over a failed one replaces it. Mods from `sdmc:/switch/isaac-recomp/mods/`
are still untested on the console.

Later the same day: the installer's text became English only (the libnx console font
has no accents; the game's launch screen is English too), and the build gives the
title and the installer an icon (`../icons/`, optional: without the files the build
keeps the generic ones). On the console, a fresh install showed the new icon on the
HOME menu and the installer's in hbmenu. Installing over an older build replaced the
icon in the title's own menu (+ on the HOME menu) right away, but the HOME menu's
tile kept the old picture; the installer now also asks ns to drop its cached control
data (`IApplicationManagerInterface` 404), which did not change the tile either.
Restarting the console was not tried. The game installed by those builds was not
started again (same program NCA inputs as the run above).

**Standalone NSP (2026-12-01, console).** Y writes the same NCAs into a PFS0
(`<content id>.nca` ×2 and `<content id>.cnmt.nca`, ids = first half of each NCA's
SHA-256) at `sdmc:/switch/isaac-recomp/isaac-repentance-ns1-recomp.nsp`. On the
console: the installer wrote it, the installed title was deleted, and Awoo Installer
1.3.6 installed the title from the NSP alone (it warns about the NCA signature, as for
any homebrew; accepted). The title started from HOME, the launcher found 22/22 files,
and the game's Mods menu listed the 17 mods from `sdmc:/switch/isaac-recomp/mods/`
in their PC load order, with the one turned off greyed out; closed with HOME → Close.
Installing it on a second console was not tried (the header key is the same on every
console, which is what makes it portable).

**Damaged copies.** The installer hashes each NCA's plaintext as it streams and
compares the first half with the id in `install.txt`; a mismatch stops the install
("copy it to the SD card again"). This came from a real case: an FTP upload resumed
over Sphaira, whose server ignores REST, left a corrupt `program.nca` on the card.

**Mods after playing the NRO.** Someone who played the NRO first has the mods in
`guest/mods/`; the installed title read only `mods/`, so none showed. It now reads
`guest/mods/` while `mods/` has no mod folder (the run log says which). On the user's
console the mods were moved to `mods/` instead, so the fallback itself is untested
on hardware.
