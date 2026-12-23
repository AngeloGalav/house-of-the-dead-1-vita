The first release (a beta) of the PS Vita port of [The House of the Dead: ReWrithe](https://github.com/TawhidI-602/The-House-of-the-Dead-ReWrithe) by Tawhid and contributors, a rewrite of The House of the Dead that combines the arcade game with its 1998 PC version. It runs as native code on the Vita, through [vitaGL](https://github.com/Rinnegatamante/vitaGL).

**No game data is included.** You need your own copies of the arcade ROM set and of the 1998 PC game.

> The game has flashing lights, which may trigger seizures in people with photosensitive epilepsy. It also has horror violence and blood, and is meant for adults.

## What's in it

- Chapters 1 to 4, with the arcade's models and textures or the PC version's
- Arcade Mode, PC Mode, Boss Mode, Chapter Select, Survival, Sonic Mode, the Gallery and the Jukebox
- A steady 60 fps in play, with the game drawn at 736 x 416 and the menus at 960 x 544
- The front touch screen as the light gun, or the sticks and buttons
- Menus redrawn for the Vita's screen and buttons
- The arcade sound, recorded from your own ROMs, or the PC version's sound and CD music

## Getting it to 60 fps

This port was hard to optimize, because a lot of it is emulated. The arcade version ran on Sega's Model 2 board, whose sound hardware is close to the Saturn's: the same sound chip (the SCSP) and its own 68000 processor. The game's 2D tile layers, its color tables and the way the board sorts polygons all have to be reproduced too, on a 444 MHz handheld CPU. Early builds ran at a few frames per second.

Most of the work went into doing less of that every frame. The arcade sound is recorded from your ROMs when you convert them, so the Vita doesn't have to emulate the sound board as it plays. 2D pictures are only redrawn and sent to the GPU where they change, and the arcade's polygons have shaders of their own. It now runs at a steady 60 fps in play, with short drops while it loads.

## Install

You need:

- a Vita with custom firmware and VitaShell, and about 350 MB free on `ux0:`
- `ur0:data/libshacccg.suprx` ([ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D) installs it)
- MAME's `hotd` ROM set, Revision A, as a `.zip`
- the 1998 PC game, as a CD image (`.cue` and `.bin`) or an installed folder
- Git and Docker on your computer, to convert the two

1. Install `hotd-rewrithe.vpk`, below, with VitaShell.
2. Convert your games with `vita/repack.sh`, from this repository.
3. Copy the resulting `hotd-rewrithe` folder into `ux0:data/`.

The [README](https://github.com/AngeloGalav/house-of-the-dead-1-vita#install) has the full steps, also for Windows. The first start is slow: the console unpacks the ROMs and compiles the shaders once.

## Known issues

- Some characters have parts of their geometry that clip.
- The Gallery's interface and controls have to be reworked. It can still be opened and used.
- The intro doesn't play again after a while on the main menu.
- The game can crash between Chapter 2 and Chapter 3, probably from running out of memory. It was seen once, in a playthrough from start to finish.
- With the arcade sound, the chainsaw can keep sounding after its owner is killed. The PC sound doesn't have this.
- The LIFE UP! picture doesn't show properly when a scientist gives you a first aid kit.
- The first start of a chapter takes about 14 seconds.
- Left out on the Vita: co-op, online play, The Typing of the Dead 0, texture packs, the CRT filter, and the Chinese, Japanese, Korean, Arabic and Hebrew languages.

If it crashes, open an issue with `vita_boot.txt`, `stderr.txt` and `settings/hotd.log` from `ux0:data/hotd-rewrithe/`. Never attach game files.

## License

GPLv3. ReWrithe's own code is under the MIT License. The license texts are in the package, and the source is this repository at the release's tag. This is a fan project, not affiliated with or endorsed by SEGA or Sony.
