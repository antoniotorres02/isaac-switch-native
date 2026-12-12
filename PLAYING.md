# Playing: Switch install, controls, PC saves and mods

This assumes you have built the NRO (and, for PC play, the `gl` executable)
following [BUILDING.md](BUILDING.md). Paths use the same variables:

```sh
R=$PWD                                   # this repository
U=$R/build/browsing-port/repo            # upstream checkout
GAME="$HOME/.local/share/Steam/steamapps/common/The Binding of Isaac Rebirth"
```

## Installing on the Switch

First time? [INSTALL.md](INSTALL.md) ([INSTALAR.md](INSTALAR.md) in Spanish) walks
through it step by step, with videos.

### With the Builder (the installer, recommended)

What the [Builder](host/builder/README.md) (or `build_all.py`, whose default is
`--format nsp`) leaves in its result folder is copied to the **root** of the SD
card:

```
sdmc:/switch/isaac-recomp-installer.nro
sdmc:/switch/isaac-recomp/install/program.nca, control.nca, install.txt
```

You need Atmosphère **with sigpatches**, and about 2.2 GB free on the SD card while
installing. On the console:

1. Open the homebrew menu and start **ISAAC RECOMP INSTALLER**.
2. Press **A**. It installs **ISAAC REPENTANCE+ NS1 RECOMP** on the HOME menu
   (about a minute) and says *Installed*.
3. Press **X** to delete the install files (1 GB), then **+** to leave.
4. Start the game from the HOME menu like any other.

Saves go in `sdmc:/switch/isaac-recomp/saves/` and mods in
`sdmc:/switch/isaac-recomp/mods/<mod folder>/`. To uninstall: System Settings →
Data Management. Installing a newer build over it replaces it and keeps the saves.

For another console, press **Y** instead: the installer writes
`sdmc:/switch/isaac-recomp/isaac-repentance-ns1-recomp.nsp`, which any NSP installer
(DBI, Awoo, Sphaira) installs on a console with sigpatches. Tested with Awoo Installer
1.3.6, which warns about the NCA signature as it does for any homebrew.

### The homebrew NRO (`--format nro`)

You need a Switch running custom firmware (tested with Atmosphère on a
Switch Lite) and a homebrew launcher that can start NROs in **Application
mode**: hbmenu opened by holding R while launching a game, or Sphaira (tested
with 1.0.8). Applet mode (hbmenu opened from the Album) does not have enough
memory, and the NRO refuses to start there.

The SD card layout:

```
sdmc:/switch/isaac-repentance-ns1-recomp.nro           the NRO you built
sdmc:/switch/isaac-recomp/
  guest/                                  game files from your PC install
    resources/packed/*.a
    resources/scripts/...
    savedatapath.txt
    mods/<mod folder>/                    optional, one folder per mod
  saves/                                  your saves (created at first start)
  settings.ini                            Switch options (created at first start)
  browsing-last-run.txt                   what the last start did, for troubleshooting
```

Copy the files with an SD card reader or over FTP (Sphaira has an FTP
server; ftpd and others work too):

1. `build/browsing-native/switch/isaac-repentance-ns1-recomp.nro` → `sdmc:/switch/isaac-repentance-ns1-recomp.nro`.
2. From your Steam folder (`$GAME`): `resources/` and `savedatapath.txt` →
   `sdmc:/switch/isaac-recomp/guest/`. The NRO only reads the 22 files listed
   in its `instance_index.json` (about 1.07 GB): the ten `resources/packed/*.a`
   archives, `resources/scripts/` and `savedatapath.txt`. Copying the whole
   `resources/` folder (about 1.5 GB, with the language packs) also works; the
   extra files are not used.
3. Optional: your PC saves into `saves/` and your mods into `guest/mods/`
   (sections below).

Then launch **ISAAC REPENTANCE+ NS1 RECOMP** from the homebrew launcher. Quit with
HOME → Close: the game shuts down normally and writes its saves.

The NRO contains the memory image of your executable. Do not share it.

## Controls

The pad goes through the game's own controller support, so the game's
controller layout applies. Two things differ from an Xbox pad:

| Button | In a run | In menus |
| --- | --- | --- |
| A, B, X, Y | shoot by position: right, down, left, up | A accepts, B goes back (by position if `a_accepts=0`) |
| + (tap) | pause, when released | START |
| + (hold about 2 s) | restart the run (the game's own restart) | START |
| − | BACK | BACK |
| L, R, ZL, ZR, sticks, D-pad | their Xbox equivalents | their Xbox equivalents |

Mod Config Menu (opened with a click of the right stick) counts as a menu
although the run keeps going under it: A accepts and B goes back.

The buttons drawn on screen are the Switch ones (`switch_glyphs=1`), using
the Switch art that ships inside the PC game. The controls drawing on the
first room's floor shows the in-run layout.

### Local co-op (up to 4 players)

Every controller connected to the console is its own player: the console
in handheld mode, a Pro Controller, a pair of Joy-Con, or one Joy-Con held
sideways. During a run, a new player presses + to join (the game's own
co-op join), picks a character on the wheel that opens at the top of the
screen and confirms with A (B cancels).

Joy-Con taken off the console stay one controller, as on the HOME Menu. To
play two people with one pair:

1. Hold each Joy-Con sideways (SL and SR on top).
2. Press SL and SR together on one of them: the pair splits into two
   players.
3. The new player presses + (left Joy-Con: −) to join the run.

Holding L on a single left Joy-Con and R on a single right Joy-Con together
for about half a second joins them back into one pair. Pairs split in the
game are joined back when it closes.

A Joy-Con held sideways:

| Button | In a run | In menus |
| --- | --- | --- |
| the four face buttons | shoot by position | the right one accepts, the bottom one goes back |
| stick | move | move |
| + or − | pause, join | START |
| SL | bomb (Xbox LB) | LB |
| SR | active item (Xbox RB) | RB |
| stick click | pill or card (Xbox LT) | LT |

Dropping a trinket or pocket item (Xbox RT) has no button on a single
Joy-Con. Holding + to restart the run works only for player 1.

## settings.ini

`sdmc:/switch/isaac-recomp/settings.ini` is created with the defaults the
first time the game starts. Edit it with any text editor; `1` is on and `0`
is off. Changes apply at the next start.

```ini
# Draw Nintendo Switch buttons instead of the Xbox ones.
switch_glyphs=1

# In menus A accepts and B goes back. 0: by position like an Xbox pad
# (the bottom button, B, accepts). In play the buttons always shoot by
# position.
a_accepts=1

# The game updates 30 times a second and draws a second frame between
# two updates. Where that does not fit in the time (heavy rooms, the
# water floors) the whole game slows down. 1: skip the in-between frame
# only then, so the game keeps its speed. 2: always skip it (30 fps,
# the most headroom). 0: always draw it.
frame_skip=1

# Feed the GPU from a second CPU core while the game runs on the first.
# 0: everything on one core, as older builds did.
render_thread=1

# Before the game, a check that its files are on the card and none was
# cut short by a copy; Play stays off when they are not. 0: no check.
check_game_files=1

# Options -> Fullscreen in the game zooms in on the room, as the
# console releases do; Fullscreen off is the PC view. How much: 100
# shows 426x240 points of the room instead of 480x270, the most the
# game allows; 0 makes Fullscreen look like the PC view.
zoom=100
```

**Zoom.** In the game, Options -> **Fullscreen** switches between the zoomed
view of the console releases (on, the default) and the PC view (off), at once,
even in a run. `zoom` says how far Fullscreen zooms in. The first start of a
build with this setting adds the `zoom` line and turns Fullscreen on once, so
the console view is the default for existing saves too.

The launch screen names what is missing. Only what cannot work counts: a file that
is not there or is empty, or an archive of 1 MiB or more with over 1 % gone. Other
size differences are normal (a Steam patch moves the archives a little) and only
appear in `browsing-last-run.txt`. A copy cut within its last 1 % is not noticed.

These are part of the host, not mods: they do not appear in the mods menu,
and with `switch_glyphs=0` the game's files are not touched at all.

A `settings.ini` written by an older build has no `frame_skip`,
`render_thread`, `steam_sync`, `sync_prompt` or `launcher` line; the game then uses `1`
for all of them, so the Steam Cloud sync is already on. Add a line to change it.

`frame_skip` matters on the stock clocks. In the measured heavy room (36
enemies on Flooded Caves, CPU 1020 MHz) drawing both frames took 55 ms per
update, so the game ran at about 60 % speed. Skipping the in-between frame
took 33 ms, which is full speed at 30 fps. Rooms that fit keep 60 fps with
`1`.

`render_thread` moves the graphics driver to another core. In the same room
a tick then takes 25 ms with `frame_skip=1`, so the game keeps its speed
with room to spare. It adds one frame of input latency; set it to `0` if a
problem shows up only with it on.

## Moving your PC saves

On PC, Repentance+ keeps its three save slots in Steam Cloud:
`<Steam>/userdata/<your id>/250900/remote/rep+persistentgamedataN.dat` and
`rep+gamestateN.dat` (the run in progress). The native build has Steam
stubbed and reads the same files under their local names. The content is the
same, only the name changes. `import_pc_saves.py` builds a save folder from
your Steam profile:

```sh
python3 host/import_pc_saves.py --out build/browsing-native/pc-saves
```

It writes:

```
pc-saves/
  documents/my games/binding of isaac repentance+/
    persistentgamedata1-3.dat     your three slots (unlocks, progress)
    gamestate1-3.dat              runs in progress, if any
    options.ini                   native defaults plus your PC preferences
  data/<mod directory>/saveN.dat  each installed mod's own save data
```

- The defaults are for Steam on Linux with the game under Proton. On Windows
  or with another Steam folder, pass `--steam <folder with userdata/>`,
  `--game <game folder>` and `--pc-options <Documents/My Games/Binding of
  Isaac Repentance+/options.ini>`. If you have several Steam accounts, pick
  one with `--steam-user <id>`.
- `options.ini` is not your PC file copied as-is: it starts from the native
  defaults (`SteamCloud=0`, so the local slots are read; windowed 960x540)
  and takes your preferences (volume, language, HUD, `EnableMods`…) from the
  PC file. Do not replace it with the PC one.
- Steam may rewrite the cloud files when the game closes or syncs. Close the
  game, let Steam finish syncing, then import.

For the Switch, copy the **contents** of the output folder (`documents/` and
`data/`) into `sdmc:/switch/isaac-recomp/saves/`. If that folder already has
saves you care about, back it up first: the files replace the console's.
On PC, point `ISAAC_SAVE_DIR` at the output folder.

The game writes back into the same folder: the slots, `options.ini`,
`save_backups/`, the game's `log.txt`, mod data and `mod-state/` (see below).
To keep both machines in step automatically, see [Steam Cloud saves](#steam-cloud-saves)
below. Copying saves from the Switch back to a PC by hand has not been tested. If you try
it, the names have to go back to `rep+…` in Steam's `remote/` folder, and you
should back up both sides first.

## Steam Cloud saves

The console can keep its saves in your account's Steam Cloud by talking to
Steam itself: no PC, no Steam client running, no local network.

The first time, the launch screen shows a QR code: scan it with the Steam app on
your phone and approve the sign-in. **X** on that screen signs out again, which
also ends the session on Steam; your saves stay on the card. Press B on the code
to play without syncing.

Once signed in, the screen says whether the account has the game and its
expansions. If it does not have the game the saves do not sync, and you can still
play. Building with `--no-steam` ([BUILDING.md](BUILDING.md#6-switch-nro)) leaves all
of this out.

**Uploading works on the console since 2026-11-10** (from the panel and when the
game is quit from its own menu). One upload at exit was refused once by Steam's
storage (HTTP 403) before a fix to how the upload URL is read; if an upload fails,
the panel says so and the save stays marked to upload.

Once signed in it behaves like this:

- at start, a launch screen in the style of the Steam library shows the sync
  step by step and each save file; saves that changed only on Steam are
  downloaded (the copy they replace is backed up); if both sides changed, a
  dialog asks which copy to keep. The game starts when you press A on **Play**
  (+ leaves, Y retries a sync that failed);
- at exit, the slots you played are uploaded: quit from the game's own menu
  (B on the title screen, then **Yes** to "Are you sure you want me to
  die?"), or close it with HOME → Close Software, which lets it quit
  normally and upload before the console ends it (it has 15 seconds for
  that);
- in the game, **hold − and press +** for the Steam Cloud panel: **A** uploads
  the saves that changed right now and says whether it worked (a missing
  connection shows as "Upload failed" with the reason), **X** turns the upload
  when the game closes on or off, **B** (or − and + again) closes it. A run
  pauses when the panel opens. If the upload when the game last closed failed,
  the panel says so the next time.

`settings.ini` has `steam_sync=1` (0 turns it off), `sync_prompt=1` (0 makes
the newest copy win without asking), `auto_upload=1` (0: nothing is uploaded
when the game closes, only from the panel) and `launcher=1` (0 starts the game
straight away, with no screen, and then only a token copied from a PC signs in).

[STEAM-CLOUD.md](STEAM-CLOUD.md) has the sign-in details, the rules, what was
measured, what is not tested yet, and the risks of using an unofficial Steam
client with your account.

## Mods

Mods from the Steam Workshop work, including Lua mods. They were tested with
17 mods at once (EID, Mod Config Menu, Enhanced Boss Bars, Planetarium
Chance, Boss Rush Wave Counter and others) together with their saved data.

### Adding mods

1. On PC, subscribe in the Workshop and start the game once: it places each
   mod in `$GAME/mods/<name>_<workshop id>/`. A mod is a folder with a
   `metadata.xml`; folders without one are ignored by the game.
2. Copy each mod folder **as is** (keep the folder name) to:
   - Switch, game installed with the installer: `sdmc:/switch/isaac-recomp/mods/<folder>/`
     (created at the first start; while it has no mod, the installed game reads the
     NRO's `guest/mods/` instead)
   - Switch, homebrew NRO (`--format nro`): `sdmc:/switch/isaac-recomp/guest/mods/<folder>/`
   - PC: `<instance>/mods/<folder>/` (see [Playing on PC](#playing-on-pc))
3. Mod save data (Mod Config Menu settings, EID options, …) is not in the mod
   folder. As on PC it is in `data/<directory>/`, where `<directory>` is the
   one in the mod's `metadata.xml` (`mod config menu` for the folder
   `mod config menu_3701683951`). `import_pc_saves.py` copies it; by hand,
   copy `$GAME/data/<directory>/` to `saves/data/<directory>/`. Builds before
   2026-10-27 kept it in `data/<mod folder>/`; such a folder is still read
   when `data/<directory>/` does not exist yet, and the game then saves under
   the new name.

On the Switch, play mode always mounts that mods folder.

EID and Mod Config Menu work in their normal Workshop versions. Three fixes in this
host made them behave as on PC: the mods' `metadata.xml` was not found (doubled `/`
in the path), so mods loaded in folder order and kept their data under the folder
name (`native/native_stream_path.c`); the 1x1 pixel reads that `Sprite:GetTexel`
uses returned the previous frame, which broke EID's checks (patch 0007); and Mod
Config Menu selects with the button the game numbers as Xbox X, so while it is open
A and B are mapped to its select and back (`native/native_lua_state.c`).

### Turning mods on and off

Use the game's own **Mods** menu. The choice applies at the next start, as
on PC, and the host remembers it as an empty file in the save folder:
`mod-state/<folder>.off` or `mod-state/<folder>.on`. That file wins over
anything else, so:

- to turn a mod off without the menu, create `saves/mod-state/<folder>.off`;
- a mod folder that contains `disable.it` starts off until you turn it on in
  the menu;
- to remove a mod, delete its folder from `mods/` (and, if you like, its
  `mod-state` file and `data/` folder).

A disabled mod is still listed in the menu, greyed out, so it can be turned
back on; none of its files are loaded.

### Limits

- Mods run on the game's Lua 5.3.3 API, as on PC. A mod that fails logs the
  error to the game's `log.txt` (in `saves/documents/my games/binding of
  isaac repentance+/`) and the game continues, as on PC.
- Mods that need REPENTOGON or anything else that patches the Windows
  executable are not supported: there is no Windows executable here.
- The game has 768 MiB of heap. Leaving the mods menu reloads every mod's
  resources while the old ones are still in memory: 17 mods peaked at
  421.5 MiB, so very large mod collections may not fit.
- Replacing game graphics by dropping loose files into `resources/` does not
  work: the engine reads its packed archives first. Graphics have to be
  replaced through a mod's own `resources/` folder, as on PC.

## Playing on PC

The `gl` profile opens a 960x540 window with keyboard (WASD moves, arrows
shoot, E bomb, space item) and the first gamepad through the game's XInput.
Closing the window quits normally.

Without mods, the upstream game bundle is the instance:

```sh
ISAAC_NATIVE_WINDOW=1 ISAAC_SAVE_DIR=build/browsing-native/pc-saves \
  build/browsing-native/gl/isaac_native \
  "$U/output/recomp/host/isaac.segs.bin" "$U/.scratch/game-bundle" main
```

With mods, make an instance folder that shares the bundle's resources and
has its own `mods/`:

```sh
I=build/browsing-native/pc-instance
mkdir -p "$I/mods"
ln -s "$U/.scratch/game-bundle/resources" "$I/resources"
cp "$U/.scratch/game-bundle/savedatapath.txt" "$I/"
cp -r "$GAME/mods/." "$I/mods/"
ISAAC_NATIVE_WINDOW=1 ISAAC_NATIVE_MODS=1 ISAAC_SAVE_DIR=build/browsing-native/pc-saves \
  build/browsing-native/gl/isaac_native "$U/output/recomp/host/isaac.segs.bin" "$I" main
```

Add `ISAAC_NATIVE_SWITCH_GLYPHS=1` to see the Switch prompts on PC. Other
variables are listed in [DESIGN.md](DESIGN.md#environment-variables).

## Troubleshooting

`sdmc:/switch/isaac-recomp/browsing-last-run.txt` records each stage of the
last start (settings read, heap state, game started, how it ended). Look
there first.

- **It returns to the launcher at once.** If the log's `end:` line says
  `WRONG_MODE`, the launcher is in applet mode: start it by holding R while
  launching a game, or use Sphaira as a title.
- **"The software was closed because an error occurred" right at launch,
  after another homebrew ran.** Older builds of this NRO left GPU memory
  behind in hbloader's shared heap; current builds release it and fence off
  what other NROs leave. If it still happens, close the launcher completely
  (HOME → Close) and start it again.
- **Play is grey and says "NO GAME FILES".** Copy the files it names to `guest/`
  from your PC install. If the check is wrong about your card, `check_game_files=0`
  in `settings.ini` turns it off, and the log lists what it found.
- **It stops while booting.** Check that the game files are under `guest/`
  exactly as in the layout above (`guest/resources/packed/…`, not
  `guest/The Binding of Isaac Rebirth/resources/…`).
- **A mod does not appear.** Its folder needs `metadata.xml` at the top
  level, directly under `mods/<folder>/`.
- **Mod settings are gone.** Copy the mod's data folder into
  `saves/data/<directory>/` (see [Adding mods](#adding-mods)).
