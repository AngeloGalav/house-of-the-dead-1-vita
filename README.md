<h1 align="center">The House of the Dead: ReWrithe for PlayStation Vita</h1>

<p align="center">
  A native PS Vita port of ReWrithe, the rewrite of the arcade game and its PC version.<br>
  Bring your own copies of the games.
</p>

<p align="center">
  <img alt="Platform: PS Vita" src="https://img.shields.io/badge/platform-PS%20Vita-2f5da8?style=flat-square">
  <a href="LICENSE"><img alt="License: GPLv3" src="https://img.shields.io/badge/license-GPLv3-5b7083?style=flat-square"></a>
</p>

<p align="center">
  <img src="docs/images/chapter1.png" width="32%" alt="Chapter 1: a zombie lunges at the player, on the Vita at 60 fps">
  <img src="docs/images/chapter1-2.png" width="32%" alt="Chapter 1: the same zombie, standing in the mansion's courtyard">
  <img src="docs/images/chapter2.png" width="32%" alt="Chapter 2: a dark hall with lit window frames">
</p>

This port plays The House of the Dead (Sega, arcade 1996 / PC 1998) from the original games' own data, as native code on the Vita's CPU and GPU. It is based on [The House of the Dead: ReWrithe](https://github.com/TawhidI-602/The-House-of-the-Dead-ReWrithe) by Tawhid and contributors: the game logic is that project's work, a C++ rewrite that combines the arcade game with its PC version. Here it runs on [vitaGL](https://github.com/Rinnegatamante/vitaGL), with shaders, menus and controls of its own.

**This port contains no game data.** You need your own copies of the arcade ROM set and of the 1998 PC game, which you convert on your computer.

> [!NOTE]
> This is a work in progress, tested on a console by one person so far. See [what is open](#status).

The game has flashing lights, which may trigger seizures in people with photosensitive epilepsy. It also has horror violence and blood, and is meant for adults.

## What it does

- Chapters 1 to 4, with the arcade's models and textures or the PC version's
- Arcade Mode, PC Mode, Boss Mode, Chapter Select, Survival and Sonic Mode, plus the Gallery and the Jukebox
- Aims for 60 fps, with the game drawn at 736 x 416 and the menus at the display's 960 x 544
- The front touch screen as the light gun, or the sticks and buttons
- Menus redrawn for the Vita: larger, with the console's buttons in the prompts
- The arcade sound, recorded from your own ROMs when you convert the data, or the PC version's sound and CD music

Co-op, online play, The Typing of the Dead 0, texture packs and the CRT filter are left out on the Vita. So are the Chinese, Japanese, Korean, Arabic and Hebrew languages.

## Install

You need:

- a PS Vita with custom firmware (HENkaku or Ensō) and [VitaShell](https://github.com/TheOfficialFloW/VitaShell), and about 350 MB free on `ux0:`
- `ur0:data/libshacccg.suprx`, the system's shader compiler, which the game compiles its shaders with ([ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D) installs it)
- the arcade ROM set: MAME's `hotd`, **Revision A only**, as a `.zip`
- the 1998 PC game: a CD image (`.cue` with its `.bin` files), or the folder of an installed copy (the one with `THOTD.EXE`). The CD image is the better choice, because it has the music. An unpatched US or European copy works best
- on your computer: Git and Docker (or Podman, with `HOTD_DOCKER=podman` before the commands)

1. Get `hotd-rewrithe.vpk`: from the [latest release](https://github.com/AngeloGalav/house-of-the-dead-1-vita/releases), or build it yourself with `vita/build.sh`, which writes `build-vita/hotd-rewrithe.vpk`. Copy it anywhere on `ux0:`, open it in VitaShell and confirm.
2. Convert your games. Your own files are only read, never changed:
   ```sh
   git clone https://github.com/AngeloGalav/house-of-the-dead-1-vita hotd-vita && cd hotd-vita
   vita/repack.sh "/path/to/hotd.zip" "/path/to/The House of the Dead.cue"
   ```
   The first run also makes the Docker image with the tools, so it takes longer. A `MISSING` line means that your copy lacks that file; `another version` means that the file differs from the checked release.
3. Copy the folder `build-vita/data/hotd-rewrithe` (about 190 MB) into `ux0:data/` on the Vita, over VitaShell's USB or FTP, so that you get `ux0:data/hotd-rewrithe/hotd.zip`.

The first start is slow: the console checks the ROMs, unpacks them and compiles the shaders, then keeps the results. To update, install the new VPK over the old one. Your data, settings and scores stay where they are.

### Windows, step by step

The scripts need a Linux shell, which Windows has in WSL.

1. Open **PowerShell** as administrator, run `wsl --install -d Ubuntu`, and restart the PC if it asks. Open **Ubuntu** from the Start menu and choose a user name and password.
2. Install [Docker Desktop](https://www.docker.com/products/docker-desktop/) and start it. In *Settings*, *Resources*, *WSL integration*, turn on **Ubuntu**. Docker Desktop has to stay open while the converter runs.
3. In the **Ubuntu** window, paste these lines one at a time, with your own paths in the last one. Your `C:` drive is at `/mnt/c` there, so `C:\Games\hotd.zip` becomes `/mnt/c/Games/hotd.zip`:
   ```sh
   cd ~
   git clone https://github.com/AngeloGalav/house-of-the-dead-1-vita hotd-vita
   cd hotd-vita
   vita/repack.sh "/mnt/c/Games/hotd.zip" "/mnt/c/Games/HOTD/The House of the Dead.cue"
   ```
4. Still there, run `explorer.exe build-vita` to open the results in Explorer, and copy `data\hotd-rewrithe` into `ux0:data/` on the Vita (VitaShell's USB or FTP mode).

If something goes wrong:

- **`docker: command not found`, or it cannot connect to the Docker daemon**: Docker is not installed or not running. On Windows, check the WSL integration too.
- **Nothing is drawn**: `ur0:data/libshacccg.suprx` is probably missing.
- **The game doesn't find its files**: they may be one folder too deep. The Vita needs `ux0:data/hotd-rewrithe/hotd.zip`, not `ux0:data/hotd-rewrithe/hotd-rewrithe/hotd.zip`.
- **The arcade sound setting plays the PC's sounds**: `arcade_snd/` is missing. `vita/repack.sh --arcade-sound "/path/to/hotd.zip"` makes only that folder, and `vita/console.sh sound` copies it.
- **It crashes or stops**: open an issue with `vita_boot.txt`, `stderr.txt` and `settings/hotd.log` from `ux0:data/hotd-rewrithe/`. Never attach game files.

## Controls

| Button | In game | In menus |
| --- | --- | --- |
| Touch screen | Aim and shoot where you touch | Choose |
| Left stick | Aim | |
| Right stick | Fine aim | |
| Cross | Shoot | Confirm |
| Circle | Reload | Back |
| L / R, Square | Reload | |
| Triangle | Crosshair back to the middle | |
| D-Pad | Left / right: change weapon (Survival) | Move |
| START | Pause; join and continue | |

The controls are the same in every mode, and can be changed in the options. The rear touch pad is off.

## Status

What works, what is open and what differs from the PC version: [STATUS.md](STATUS.md).

## Building and working on it

The toolchain runs in Docker, with VitaSDK, vitaGL and the other libraries at pinned versions ([vita/Dockerfile](vita/Dockerfile)). `vita/build.sh` builds the package. `vita/build.sh clean` does it from nothing, and deletes `build-vita/` first, **with the converted data, logs and backups in it**.

| Doc | What's in it |
| --- | --- |
| [STATUS.md](STATUS.md) | The port's state, the measurements and the to-do list |
| [docs/vita.md](docs/vita.md) | How the Vita build is laid out, logs, switches and testing |
| [docs/rewrithe.md](docs/rewrithe.md) | The original project's README: modes, options and the PC versions |
| [docs/decompilation.md](docs/decompilation.md), [docs/formats.md](docs/formats.md) | How the original programs and their files work |
| [docs/port.md](docs/port.md) | How the game logic was ported |
| [CHANGELOG.md](CHANGELOG.md) | ReWrithe's changes, version by version |

To test on a console, `vita/console.sh` puts a build on it over Wi-Fi and fetches its logs ([how](docs/vita.md#on-the-console)). `vita_boot.txt`, `stderr.txt` and `settings/hotd.log` are next to the game data: attach them to a report of a crash.

## Thanks

- [The House of the Dead: ReWrithe](https://github.com/TawhidI-602/The-House-of-the-Dead-ReWrithe) by Tawhid and contributors, the game this port is made from
- [vitaGL](https://github.com/Rinnegatamante/vitaGL) and vitaShaRK by Rinnegatamante, and the [VitaSDK](https://vitasdk.org/) team
- The [MAME](https://www.mamedev.org/) team, for the Model 2 hardware knowledge and the sound chip's emulation, and Karl Stenerud for the [Musashi](https://github.com/kstenerud/Musashi) 68000 core
- [SDL](https://www.libsdl.org/), [stb](https://github.com/nothings/stb) and [dr_libs](https://github.com/mackron/dr_libs)
- [Xelu](https://thoseawesomeguys.com/prompts) and [Kenney](https://kenney.nl), for the button prompts

The full list is in [NOTICE.md](NOTICE.md) and [CREDITS.txt](docs/release/CREDITS.txt).

## License

This port is released under the [GNU General Public License v3.0](LICENSE). ReWrithe, which it is made from, is under the MIT License, and its code stays available under those terms ([LICENSE-MIT.txt](LICENSE-MIT.txt)). Bundled third-party code and assets keep their own licenses ([NOTICE.md](NOTICE.md)).

This is a fan project, not affiliated with or endorsed by SEGA or Sony. *The House of the Dead* is a trademark of SEGA and PlayStation Vita is a trademark of Sony Interactive Entertainment.

## AI disclosure

Much of this port's code, documentation and commit messages was written with AI coding agents, including Claude Code. A person directs the work, decides what goes in and tests the builds on a real console. The original project also used AI tools ([its note](docs/rewrithe.md)). Expect mistakes.
