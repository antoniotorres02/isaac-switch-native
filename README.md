# Isaac Switch Native

A native Nintendo Switch (libnx homebrew) host for **The Binding of Isaac:
Repentance+ for PC** (the version Steam ships today, v1.9.7.20), built on the static recompilation of
[the-browsing-of-isaac](https://github.com/xreamm1/the-browsing-of-isaac).
The same host also runs on x86-64 Linux.

The game is the real PC code, recompiled ahead of time from the Windows
executable into C and then compiled for the Switch's ARM CPU. It is not an
emulator and not a remake. On a Switch running homebrew:

- the full game plays, with graphics (EGL/GLES3 on Mesa) and sound (OpenAL);
- your PC saves carry over, including the run in progress;
- Steam Workshop mods work, Lua ones included, and the game's Mods menu turns
  them on and off;
- the buttons drawn on screen are the Switch ones, A accepts and B goes back
  in menus (both can be turned off in `settings.ini`), and holding +
  restarts a run;
- a launch screen checks that the game's files are on the card before it offers
  Play;
- optionally, the console signs in to Steam with a QR code from the Steam app,
  downloads your Steam Cloud saves before you play and uploads them when the game
  closes or from an in-game panel (hold − and press +), with no PC involved. It is an
  unofficial Steam client: read the [risks](STEAM-CLOUD.md#risk). It is left out
  unless you ask for it.

**This repository contains no game code, data or assets, and no tool or
method for removing the game's copy protection.** You need your own
purchased copy of the game, and you build everything yourself from it.

## Install it (step by step, no technical knowledge needed)

**Read [INSTALL.md](INSTALL.md)** (en español: **[INSTALAR.md](INSTALAR.md)**). In
short: download one program, click through its six pages, copy the result to the SD
card, and run the installer on the Switch. Or watch it (captions, no voice):

| Windows (9 min) | Linux (7 min) |
| --- | --- |
| [![Install tutorial, Windows](docs/tutorial/thumb-windows-en.jpg)](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-windows-en.mp4) | [![Install tutorial, Linux](docs/tutorial/thumb-linux-en.jpg)](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-linux-en.mp4) |
| [English](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-windows-en.mp4) · [Español](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-windows-es.mp4) | [English](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-linux-en.mp4) · [Español](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-linux-es.mp4) |

All four videos are also on the [tutorial page](https://github.com/antoniotorres02/isaac-switch-native/releases/tag/tutorial).

Where things go on the SD card once it is installed:

| What | Where |
| --- | --- |
| Saves | `sdmc:/switch/isaac-recomp/saves/` |
| Mods (Steam Workshop folders, as they are) | `sdmc:/switch/isaac-recomp/mods/<mod folder>/` |
| Options | `sdmc:/switch/isaac-recomp/settings.ini` |

EID and Mod Config Menu work in their normal Workshop versions: the port fixes what
used to break them ([details](INSTALL.md#mods)).

Two Switches? The installer's **Y** button saves a standalone `.nsp` that DBI, Awoo or
Sphaira install on your other console ([how](INSTALL.md#on-another-console-a-standalone-nsp-optional)).

## Build it

**[Isaac Switch Builder](host/builder/README.md)** is a program for Windows and
Linux that does the whole build from your Steam install, with a window that explains
each step: it finds the game, suggests the files it needs, installs or opens Docker
Desktop if needed, shows the progress, and copies the result to the SD card.
Download it from the [latest release](https://github.com/antoniotorres02/isaac-switch-native/releases/latest).
Tested end to end on Windows 11 and on Ubuntu.

What it leaves on the SD card is an installer: on the console, open it from the homebrew
menu and press A, and the game appears on the HOME menu (Atmosphère with sigpatches
is needed). [PLAYING.md](PLAYING.md) has the details.

> **It needs the game's executable without Steam's DRM.** Neither the program nor
> this repository removes it or explains how. Whether and how you do it is your
> decision and your responsibility under the law that applies to you.

The same build with one Docker command is in [GUIDE.md](GUIDE.md).

## Documentation

| Document | What it covers |
| --- | --- |
| [INSTALL.md](INSTALL.md) · [INSTALAR.md](INSTALAR.md) | Step by step for everyone: what you need, the program, the Switch, mods, saves, problems |
| [host/builder/README.md](host/builder/README.md) | The builder program: download, the six pages, the command line, how it works |
| [GUIDE.md](GUIDE.md) | The same build with Docker and one command |
| [BUILDING.md](BUILDING.md) | Requirements, the upstream pipeline, the PC build and the Switch NRO, by hand |
| [PLAYING.md](PLAYING.md) | Installing on the Switch, controls, `settings.ini`, PC saves, adding and toggling mods, playing on PC, troubleshooting |
| [STEAM-CLOUD.md](STEAM-CLOUD.md) | Steam sign-in and Cloud saves from the console: how it works, what was measured, what does not work yet, the risks, and building without it |
| [DESIGN.md](DESIGN.md) | How the host works, what was changed and why, and what was measured on hardware |

## Inspiration and credits

This project exists because of
**[the-browsing-of-isaac](https://github.com/xreamm1/the-browsing-of-isaac)
by xreamm**, which made Repentance+ playable in a browser tab by recompiling
its Windows executable to WebAssembly. Its pipeline (Ghidra export, the
P-code → C lifter, the memory image, the Win32/GL/audio host and the mod
support) does the hard part. This repository adds a native host for that
lifted C: PC and Switch platform layers, the fixes the native build needed
(listed in [DESIGN.md](DESIGN.md#corrections-to-the-upstream-pipeline)) and
the Switch-specific features. It works on a checkout of upstream at a pinned
commit, with a one-line local change to its PE hash check and a few patches to
its host sources (`host/patches/`).

Also used or built on:

- [REPENTOGON](https://github.com/TeamREPENTOGON/REPENTOGON): function
  signatures, through upstream;
- [Ghidra](https://github.com/NationalSecurityAgency/ghidra) and
  [pypcode](https://github.com/angr/pypcode): analysis and lifting;
- [devkitPro](https://devkitpro.org/) (devkitA64, libnx, switch-tools) and
  its portlibs, including [Mesa](https://www.mesa3d.org/) and
  [OpenAL Soft](https://github.com/kcat/openal-soft);
- [Lua 5.3.3](https://www.lua.org/), [GLFW](https://www.glfw.org/) for the
  PC window, and [Emscripten](https://emscripten.org/) for upstream's
  pipeline;
- [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere),
  [Sphaira](https://github.com/ITotalJustice/sphaira) and
  [sys-botbase](https://github.com/olliz0r/sys-botbase), the environment the
  hardware tests ran in.

*The Binding of Isaac: Repentance+* is by Edmund McMillen and Nicalis. This
project is not affiliated with or endorsed by them, by Nintendo, by Valve or
by xreamm.

## License

The code in this repository is free software under the
[GNU General Public License v3.0 or later](LICENSE), the same license as
the-browsing-of-isaac, whose code it is built and linked with.

The license covers this project's own work only. It gives no rights to *The
Binding of Isaac: Repentance+*: the game's code, assets and name belong to
their owners. Anything you build with this repository from your copy of the
game (the lifted C, the memory image, the PC executable, the NRO) contains
material derived from the game. Keep it for your own use and do not
distribute it.
