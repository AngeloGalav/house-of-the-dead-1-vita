The second release of the PS Vita port of [The House of the Dead: ReWrithe](https://github.com/TawhidI-602/The-House-of-the-Dead-ReWrithe) by Tawhid and contributors, a rewrite of The House of the Dead that combines the arcade game with its 1998 PC version. It runs as native code on the Vita, through [vitaGL](https://github.com/Rinnegatamante/vitaGL).

**No game data is included.** You need your own copies of the arcade ROM set and of the 1998 PC game.

> The game has flashing lights, which may trigger seizures in people with photosensitive epilepsy. It also has horror violence and blood, and is meant for adults.

## New in 0.9.1

- **Chapter changes:** the crash between Chapter 2 and Chapter 3 came from running out of graphics memory. The old chapter is now removed from memory before the next one loads, and a loading screen shows meanwhile.
- **LIFE UP!** shows properly when a scientist gives you a first aid kit.
- **Arcade sound:** the chainsaw stops when its owner is killed.
- **The intro** plays again after 30 seconds without a button on the main menu.
- **The main menu** opens with an item already selected, and going back returns to the item you used last.
- **The Gallery** has a new page made for the Vita, with larger text and everything on the console's buttons. The floor reflection is gone, to make it faster. The Cut-scenes section is left out for now, and the Attract Demo button with it.
- **Loading:** one of the slow steps in a chapter's first start does less work.

**Updating from 0.9.0:** install the new `hotd-rewrithe.vpk` over the old one. Your converted game files in `ux0:data/hotd-rewrithe` stay as they are.

## What's in it

- Chapters 1 to 4, with the arcade's models and textures or the PC version's
- Arcade Mode, PC Mode, Boss Mode, Chapter Select, Survival, Sonic Mode, the Gallery and the Jukebox
- A steady 60 fps in play, with the game drawn at 736 x 416 and the menus at 960 x 544
- The front touch screen as the light gun, or the sticks and buttons
- Menus redrawn for the Vita's screen and buttons
- The arcade sound, recorded from your own ROMs, or the PC version's sound and CD music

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
- The new chapter change is confirmed on a Vita from Chapter 1 to Chapter 2. The later ones (2 to 3, 3 to 4) use the same code, but were only tested on a PC so far. If the game crashes on a loading screen between chapters, please open an issue. Chapter Select starts any chapter directly.
- The first start of a chapter takes about 14 seconds.
- Left out on the Vita: co-op, online play, The Typing of the Dead 0, texture packs, the CRT filter, and the Chinese, Japanese, Korean, Arabic and Hebrew languages.

If it crashes, open an issue with `vita_boot.txt`, `stderr.txt` and `settings/hotd.log` from `ux0:data/hotd-rewrithe/`. Never attach game files.

## License

GPLv3. ReWrithe's own code is under the MIT License. The license texts are in the package, and the source is this repository at the release's tag. This is a fan project, not affiliated with or endorsed by SEGA or Sony.
