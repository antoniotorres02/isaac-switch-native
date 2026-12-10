# Install guide (step by step)

*En español: [INSTALAR.md](INSTALAR.md).*

This guide takes you from "I have Isaac on Steam" to "Isaac is on my Switch's HOME
menu". No programming needed: one program does the work and you click buttons.

## Watch it first

Two short videos show every click, with captions and no voice. They show version
0.2.5: the window looks different now, and it can also remove the DRM with
Steamless (step 2 below).

| | English | Español |
| --- | --- | --- |
| **Windows** (9 min) | [Watch / download](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-windows-en.mp4) | [Ver / descargar](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-windows-es.mp4) |
| **Linux** (7 min) | [Watch / download](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-linux-en.mp4) | [Ver / descargar](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-linux-es.mp4) |

## What you need

1. **The Binding of Isaac: Rebirth** on Steam with **every expansion**
   (Afterbirth, Afterbirth+, Repentance and Repentance+), installed and updated.
2. **The game's executable without Steam's DRM.** If you do not have it, the
   program can make it from a copy of your `isaac-ng.exe` with
   [Steamless](https://github.com/atom0s/Steamless), a third-party tool (by atom0s,
   CC BY-NC-ND 4.0 licence) that it downloads only if you ask for it and accept the
   notice. Removing the DRM is your decision and your responsibility: do it only with
   your own bought copy, and check first that the law that applies to you allows it.
3. A **Switch with Atmosphère and sigpatches** (homebrew). How to set that up is
   not covered here.
4. A **PC with Windows 10/11 or Linux**, 8 GB of RAM and 10 GB of free space.
5. Your Switch's **SD card** and a way to put it in the PC (a card reader).

## 1. Download the program

Go to the [latest release](https://github.com/antoniotorres02/isaac-switch-native/releases/latest)
and, under **Assets**, download:

- Windows: `isaac-switch-builder.exe`. If Edge warns you, choose **Keep**
  (and then **Keep anyway**).
- Linux: `isaac-switch-builder-linux`. Right-click it → **Properties** → turn on
  **Executable as Program**.

## 2. Follow the program's pages

Double-click the program. It has six pages; on each one, do what it says and press
**Next**:

1. **The game**: it finds Isaac in Steam by itself.
2. **The executable**: press **Search automatically** to find the one without DRM.
   If you do not have it, press **Remove the DRM with Steamless…**, read the notice
   and, if you agree, tick its three boxes and press **I accept**: it downloads Steamless (about 600 KB) and, when the build
   starts, runs it on a copy of Steam's `isaac-ng.exe`. Your Steam folder is not
   touched.
3. **Docker** (only the first time): the program uses Docker to build.
   - Windows: press **Install Docker Desktop**, then **Install WSL** if it asks,
     and **Restart Windows** once. Open the program again afterwards.
   - Ubuntu/Debian: press **Copy the command**, paste it in a terminal
     (Ctrl+Alt+T, then Ctrl+Shift+V), press Enter and type your password. Log out and
     back in.
   - Then press **Download the image** (about 230 MB, only once).
4. **Ready**: press **Check everything**, then **Start the build**.
5. **Building**: it takes **10 to 40 minutes**, depending on the PC. You can press
   **Stop** and later **Carry on from where it was**.
6. **Done!**: put the Switch's SD card in the PC, press **Refresh** and then
   **Copy to the SD card**. Eject the card safely and put it back in the Switch.

## 3. Install it on the Switch

1. Open the **homebrew menu**: hold **R** while you start any game from the HOME
   menu, and keep holding until the homebrew menu appears.
2. Choose **ISAAC RECOMP INSTALLER** and press **A**.
3. Press **A** to install. After about a minute it says **Installed**.
4. Press **X** to delete the install files (they take 1 GB), then **+** to leave.
5. The game is now on the HOME menu as **ISAAC REPENTANCE+ NS1 RECOMP**.

### On another console: a standalone .nsp (optional)

To put the game on a second Switch of yours, press **Y** in the installer instead of
(or after) **A**. It saves
`sdmc:/switch/isaac-recomp/isaac-repentance-ns1-recomp.nsp` (about 1.1 GB). Copy that
file to the other console and install it with the NSP installer you use there (DBI,
Awoo Installer, Sphaira...). The installer warns that the NCA signature is invalid,
as it does for any homebrew: accept it (in Awoo, **Yes, I understand the risk**). That
console needs sigpatches too. It is your copy of the game: do not share it.

(Copying the installer and the `install` folder to the other console's SD card and
running the installer there works too.)

## 4. Play

Start it from the HOME menu, then press **Play** on the first screen.

To quit, press **HOME** and then **X (Close)**: the game closes properly and keeps
your progress.

## Where things are on the SD card

| What | Where |
| --- | --- |
| Your saves | `sdmc:/switch/isaac-recomp/saves/` |
| **Mods** | `sdmc:/switch/isaac-recomp/mods/<mod folder>/` |
| Options | `sdmc:/switch/isaac-recomp/settings.ini` |

These folders are created the first time you start the game.

If you played the older homebrew version (the NRO) first, your mods are in
`sdmc:/switch/isaac-recomp/guest/mods/`. The installed game reads them from there
while `mods/` is empty, but it is better to move them to `mods/`.

## Mods

Mods from the Steam Workshop work, Lua mods included (tested with 17 at once).

1. On your PC, subscribe to the mod in the Steam Workshop and start the game once.
   Steam puts each mod in the game's `mods` folder (in Steam: right-click the
   game → **Manage** → **Browse local files** → `mods`).
2. Copy each mod's folder, **without renaming it**, to
   `sdmc:/switch/isaac-recomp/mods/` on the SD card.
3. Start the game. Turn mods on and off in the game's own **Mods** menu, as on PC.

To remove a mod, delete its folder.

**EID and Mod Config Menu.** Use the normal Workshop versions: there is no special
version to download. They used to misbehave on this port (EID missing from Mod Config
Menu, Mod Config Menu options that could not be changed, EID descriptions appearing
and disappearing). The causes were in the port, not in the mods, and the port fixes
them:

- the game did not find the mods' `metadata.xml`, so mods loaded in the wrong order
  and saved their settings in the wrong folder;
- a screen read that mods use (EID relies on it) returned the previous frame;
- in Mod Config Menu, **A** selects and **B** goes back, as you would expect on a
  Switch.

Mods that need REPENTOGON do not work: it patches the Windows game, and there is no
Windows game here. Very large mod collections may not fit in the Switch's memory.

## Bring your PC saves (optional)

Close the game on the PC and let Steam finish syncing. Your saves are in Steam's
folder: `Steam/userdata/<a number>/250900/remote/`.

1. Start the game on the Switch once, so it creates its folders, and close it.
2. Copy these files from `remote/` to
   `sdmc:/switch/isaac-recomp/saves/documents/my games/binding of isaac repentance+/`,
   **removing `rep+` from the start of each name**:
   - `rep+persistentgamedata1.dat` → `persistentgamedata1.dat` (and the same for 2
     and 3): your unlocks and progress;
   - `rep+gamestate1.dat` → `gamestate1.dat` (and 2, 3), if they exist: runs in
     progress.

This replaces the console's saves for those slots. Do not copy the PC's `options.ini`.
[PLAYING.md](PLAYING.md#moving-your-pc-saves) has a script that does it, including the
mods' settings.

## Update or uninstall

- **Update**: build again with the new version of the program and install the same
  way. Your saves and mods stay. The HOME menu may keep showing the old picture for
  the game; the game itself is the new one.
- **Uninstall**: on the HOME menu, highlight the game, press **+** → **Data
  Management** → **Delete Software**. Your saves and mods stay on the SD card.

## If something goes wrong

- **The installer says "Install FAILED"**: your Atmosphère needs **sigpatches**.
- **The game is not on the HOME menu**: run the installer again and wait for
  **Installed**.
- **The first screen says files are missing**: copy to the SD card again and run
  the installer again; the copy may have been cut short.
- **The program cannot start Docker**: on Windows, open Docker Desktop once and
  wait until it says it is running; on Linux, log out and back in after installing
  it.
- More: [PLAYING.md](PLAYING.md) (controls, options, troubleshooting) and
  [host/builder/README.md](host/builder/README.md) (the program in detail).

**Do not share what you build**: it contains the game's executable.
