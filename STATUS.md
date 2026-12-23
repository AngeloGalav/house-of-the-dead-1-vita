# PS Vita port: status

Last updated: 2026-12-23. **Tests run on the console only** (Vita3K is no longer used).

## In short

The VPK (7.8 MB) builds in Docker and the game runs on a real console: Chapter 1 is playable with sound at a locked 60 fps
with the arcade models, at the full picture size (2026-12-22). The tenth
round is v0.9.0, the first release (2026-12-23): played on the console to the ending, at 58 fps or more in 93% of the seconds.

### v0.9.1

Fixed on 2026-12-23, checked on a PC; **the last form of the chapter change on the console from
Chapter 1 to 2 (141 MB of heap in use with the old world gone, 9.5 s), not yet 2 to 3 and 3 to 4**:

- [x] The arcade sound: the chainsaw went on after its owner was killed. `0xA01356` stops it on the board, and `kCuts` missed
      that pair. Also `0xBE5000`, which silences every sound but the songs, did nothing (the elevator's hum ends only by it).
- [x] The LIFE UP! picture: it stands at the near plane, 1 unit from the eye, and the Vita's GPU has no depth clamp: cut
      away. `Renderer::nearPush` moves such small objects just behind the plane (on a PC: `HOTD_NO_DEPTH_CLAMP=1`). The
      shot's flash too.
- [x] The crash from Chapter 2's end to Chapter 3: the new world's vertices were sent while the old world was still in the
      graphics memory (57 MB free); no buffer, and a copy to address 0. The old one goes first now, and the change shows the
      loading picture instead of a picture that stands still for ~8 s. (Then Chapter 1 to 2 ran out of the heap on the console,
      with the arcade models: the old world stayed in main memory. All of it goes first now.)
- [x] The intro plays again after 30 s without a button on the main menu (the story, then the title; any button: the menu).
- [x] The main menu opens with an item chosen, a group with its first one, and Back returns to the item used last.
- [x] The Gallery has a page of its own (`src/game/gallery_vita.cpp`): larger letters, everything on buttons the console has
      (docs/vita.md), no reflection on the floor (it drew the model and the stage twice). Its Cut-scenes page is written too,
      but left out for now (`kScenesTab`).
- [x] Loading: the coplanar layers (4.7 s of a chapter's first start on the console) pass over the triangles too far apart:
      the same layers in every chapter, about twice as fast on one core of a PC. To measure on the console.

Open:

- [ ] Some characters' parts still clip (which ones, and where).
- [ ] The README: a try of its Windows (WSL) steps.
- [ ] Loading: the rest of the ~14 s of a chapter's first start.

## How to use it

| Step | Command |
|---|---|
| Build (the Docker image the first time) | `vita/build.sh` → `build-vita/hotd-rewrithe.vpk` |
| Build with vitaGL's checks and GL error log | `vita/build.sh gldebug` → `build-vita-gldebug/hotd-rewrithe.vpk` |
| The data, from the player's files | `vita/repack.sh hotd.zip "<...>.cue"` → `build-vita/data/hotd-rewrithe/` (166 MB) |
| Only the arcade sound, recorded from the emulated board (~1 min) | `vita/repack.sh --arcade-sound hotd.zip` → `build-vita/data/hotd-rewrithe/arcade_snd/` (19 MB) |
| The Cg compiler test homebrew | `vita/build.sh shadertest` → `build-vita-shadertest/shadertest.vpk` |
| Console: address, VPK, data, eboot, logs | `vita/console.sh ip <ip>`, `vpk`, `data`, `sound`, `install`, `pull` |

On the console:
- `ux0:data/hotd-rewrithe/` holds `hotd.zip`, `pc/`, `pc/Music/` and `arcade_snd/` (without it "Arcade" plays the PC sound).
- `ur0:data/libshacccg.suprx` is needed too.
- The logs are in `ux0:data/hotd-rewrithe/`: `vita_boot.txt`, `stderr.txt` and `settings/hotd.log`.

## Done

- [x] Docker:
      - VitaSDK pinned by digest;
      - vitaGL `c2b3b8ab` (NO_DEBUG, NO_SPLASHSCREEN), plus a checking build of it for `gldebug`;
      - Musashi, MAME's SCSP, stb and dr_libs at the CI's commits;
      - m68kops generated in the image.
- [x] CMake: the Vita target (`HOTD_GAME_ONLY`):
      - every source compiles;
      - the link uses `--wrap` (main, SDL_GL_*, the window, printf, malloc), pthread as a whole archive, and padding
        of the text segment for `vita-elf-create`;
      - the eboot is stripped.
- [x] Repack in Python: from the `.cue`/`.bin` (or an installed folder) it takes the 156 checked files, 38 more of
      the game's files, and the CD audio ripped to OGG (tracks 2 and 6 swapped, as the original setup does).
- [x] VPK (7.4 MB):
      - eboot and param.sfo (`HOTD00001`, APP_VER from the project's version, ATTRIBUTE2=12);
      - a neutral LiveArea (a crosshair, none of the game's art);
      - the game's `data/` folder, without Chinese, Japanese, Korean, Arabic and Hebrew and with the PlayStation button prompts only.
- [x] Start-up:
      - clocks at their highest;
      - a 240 MB newlib heap (the console has 347 MB of user RAM; vitaGL takes the rest but 16 MB);
      - the game on a thread with a 4 MB stack;
      - arguments pointing at `ux0:data/hotd-rewrithe`;
      - a fixed 960×544 window.
- [x] Logs:
      - `vita_boot.txt`: the start-up's steps, uncaught exceptions, out-of-memory with the size and the heap's use;
      - with `ux0:data/hotd-rewrithe/bigalloc.txt` present, also every allocation of 128 KB or more, with its caller;
      - every log line also goes through sceClibPrintf.
- [x] Graphics: the Quest port's OpenGL ES path, plus the `render/gl_vita.cpp` shim on vitaGL:
      - the 13 GLSL 3.30 shaders rewritten in Cg (`render/vita_shaders.cpp`), compiled on the console and cached in
        `ux0:data/hotd-rewrithe/shaders/`;
      - `gl_VertexID` as attribute 15;
      - `gl_FragCoord` from WPOS;
      - texture arrays as a 2D atlas;
      - R16UI textures as luminance+alpha;
      - float, half and integer uploads converted.
- [x] Uniforms safe on vitaGL:
      - the shim hands out its own locations (vitaGL's are pointers to records it frees on a relink or a delete);
      - every write is cut to the size the Cg declares;
      - every uniform array is `float4` (vitaGL wrote `float` / `float3` arrays past their buffer, into newlib's heap).
- [x] printf on stb_sprintf: the VitaSDK's newlib has no `%zu` and crashed on it.
- [x] Memory:
      - the PC sprite pages are decoded on first use, with an LRU cache (it was ~290 MB);
      - the arcade ROM regions are shared between the parts that read them (`readShared`);
      - no live menu background and no runtime for the settings pictures;
      - the PC Mode extras' portraits are not made on the console (~100 MB of textures);
      - no next chapter's world loaded ahead (HOTD_NO_VIEW_PREFETCH);
      - the Remake menu's layers at the screen's 544 lines (they were 1692 x 960, composed by the CPU).
      - main_data mapped in the runtime's memory onto the loaders' shared copy (`Mem::alias`: 48 MB less);
      - arcade texture shades packed two a byte (2 MB a texture set, in RAM and VRAM; the Cg unpacks them);
      - the sound ROMs' "read once" copies freed once the board has its own.
      - polygons.bin and textures.bin read in 32 KB pages while a stage loads (`PagedRom`), not held whole;
      - no Arcade Sort key polygons, meshes shrunk to their size;
      - a chapter's view loads its world and its creatures' parts; every other model is built on its first draw
        (`GameView::lazyModel`, `Renderer::uploadModel`): all of the game's models were ~99 MB of vertices a chapter,
        measured on the host with the loader.

- [x] Tenth round (2026-12-23), after the ninth crashed at its start (seven objects built while `runtime.h` was being saved;
      `vita/build.sh` now stops with an error when a source changes during a build):
      - 2D pictures (`Hud::upload`) go in strips of 64 lines: an empty strip is neither sent nor drawn, an unchanged one is
        not sent again, and one read of the picture tells both (whole pictures were compared with copies, ~25 ms each);
      - the arcade 2D layer's pictures (`Arcade2D::compose`) draw again only the 8-line bands whose inputs changed, on every
        screen (the game-over screen ran at 11 fps); the chapter clear's widened wall is kept;
      - the pause is one kept texture, Boss Mode's clock is drawn as quads;
      - depth: the Model 2 sorts whole polygons by one corner, and the Vita drew each pixel at its own depth. A creature's
        polygons are now drawn toward their sort keys, at most a fifth of their distance (`kArcVs`, `ArcVertex::key`).
        Pixels unlike Arcade Sort's in three boss fights on a PC: 80,600 before, 18,500 now. The world and the props keep
        their own depth: doors and consoles, single big polygons, went behind their frames with it. Standing feet keep up
        to 5.5 units of their pull (without it they sank into the paving).

## To do (in order)

1. **Console:** the attract and the main menu run (out-of-memory fixed); next, the frame rate.
2. Check on screen:
   - which way `gl_FragCoord` (`vglFrag`) goes on the framebuffer and on FBOs;
   - the matrices' order (`mul(v, M)`);
   - the arcade and PC texture atlases.
3. Memory, still to cut (`vita_boot.txt` logs every allocation of 4 MB or more with its caller; the module loads
   0x74000 above the ELF's addresses, so subtract that before `addr2line`):
   - a vertex is 52 bytes, its polygon's attributes repeated in each of its three vertices;
   - the front end reads `main_data` again;
   - Chapter 1's world is preloaded in the background.
4. Performance:
   - 2026-12-22, seen on the console: Chapter 1 at 28-52 fps (mostly 38-46), 20-36 ms a frame
     (was ~85); the sound works:
     - blending is off for the world's solid geometry. It was on for everything, and vitaGL builds the blend into the
       fragment program: the GPU's hidden-surface removal skips blended draws, so every hidden polygon was shaded in
       full and the twin without discards could gain nothing;
     - each mesh has its solid triangles first (`Renderer::solidFirst`, `Range::solid`), and the opaque pass draws every
       item's solid part, then every item's see-through part. To check: decals and layered textures (coplanar polygons
       now rely on their depth bias alone between the two kinds);
     - the arcade 2D layer is kept between frames (`Arcade2D::keep`): only 8-line bands whose inputs changed are
       composed (the same pixels as `compose`, checked on the host over 3000 random frames), sent as 64-line strips
       (`Hud::drawKept`), and empty strips are not drawn;
     - changed pictures are sent whole again, not with `TexSubImage2D`: vitaGL first copies a recently drawn texture
       back out of the GPU's memory;
     - Sound "Auto" is the PC sound on the Vita. It was the emulated sound board (68000 + SCSP) in the audio callback;
       "Arcade" in the options still starts it. The mixer runs on the second core;
     - second round (on the console, 2026-12-22: "performance is very good", the drops almost gone, the touch aim right):
       - the sky dome showed as a box: the lean world program lit each polygon by its direction instead of Model 2's
         light table, by which every sky face is 255 (up to 23 values instead, measured on the ROM's sky models). The
         table is now in the vertex program (each polygon has one normal), for the whole world;
       - touch: SDL's pointer is in its 960 x 544 window, the game read it in the picture's 736 x 416
         (`util/vita_app.cpp`, the wraps of `SDL_PollEvent` and others);
       - hitches: the music file is read on a thread (~0.6 s), `hotd.log` is written by a thread, the polygon and texture
         regions are held in memory during play if the heap keeps 30 MB (`readWhole`; models built on first draw read
         the card, ~250 ms), else they stay on the card (the log says which);
       - the 2D layer's hash in 32-bit steps; the GL layer's own uniforms sent only when they change;
       - SELECT + R: steady 30 fps against the free rate. With vsync a frame over 16.7 ms waits for the next refresh, so
         ~17 ms of CPU a frame swings between 60 and 30: what is left is getting the CPU under 16 ms (GL draw 4-6 ms for
         140-240 draws, matching ~2, 2D layer ~2.4, ~3.5 outside the measured parts);
     - third round, for a locked 60 (on the console, 2026-12-22: "most of the stuff is fixed", 60 not reached; 42 fps on
       average at 130-170 draws, CPU 12 ms: the GPU is the limit; PC Mode crashed):
       - triangles that shot across the picture for a frame: the lean vertex program dropped a back face corner by
         corner, and the corners of a polygon seen edge-on can disagree (27 triangles in 2.4 M, in 22 of 400 random
         views of Chapter 1's models), the bent ones of the generated skins too. Now one answer a polygon, from its
         plane (`Vertex::plane`): 0;
       - the pad was never player 1's (`p1input=0`, the touch screen's mouse), so no button worked in play: START did
         not continue. It is now, next to the touch: Cross shoots, L / R / the other buttons reload, START pauses,
         joins and continues, the sticks aim;
       - CPU: `getenv` without newlib's lock (the game asks hundreds of times a frame), the blend's matching without
         maps, vitaGL's vertex layout cache; GPU: a few operations less a pixel;
       - to measure: the perf log has the game loop's four parts; `gputime.txt` logs the GPU's own time a frame;
     - fourth round (on the console, 2026-12-22: PC Mode no longer crashes, faster at the lower size, but the user wants 60 at
       the full size; the selected main menu buttons show a broken texture; loading is long):
       - PC Mode's crash: an allocation of 4.7 MB failed with 57 MB free in pieces, just after the 16 MB of ROM textures held
         for speed. An allocation that fails now gets those back and is tried again; they are only held when a large
         piece stays free;
       - the picture's size follows the GPU's time (736 x 416 down to 506 x 286, `gl_vita.cpp` pickStep; since the
         fifth round only with `dynres.txt`), measured by GXM notifications on a thread: the perf log has the GPU's vertex and pixel time;
       - the arcade polygons' colours from one table read instead of three and the gamma (`Renderer::colourTable`); it has the
         grey / sepia look too, which the lean programs left out;
       - the graphics memory fell from 90 MB free to 0.9 MB within Chapter 1: vitaGL reserves 64 KB for each vertex array,
         and each model has one. 1 KB now (`vglSetVertexAttribPoolSize`, fifth round);
     - ninth round, **built, not yet seen on the console** (checked in the PC build with a scripted pad, `HOTD_KEYS="...:pad=a"`):
       - Boss Mode after a game: the menu's blood marks (`Frontend::loadBloodArt`) read main_data.bin whole, 32 MB, on the first
         page that shows them; after a game there was no such piece left. Only the pages needed are read now (64 KB each);
       - the Gallery after a game or the intro: the last game's memory is given back first (`Host::unload`); the log of
         2026-12-23 had "arcade Chapter 1: not enough memory" there (4 MB asked, 83 MB free but in small pieces): no models.
         The 4 MB a texture set is built in is asked for once a chapter now (`texramWork_`), a chapter that failed is tried
         again with the next entry, and the log has the memory before each load ("gallery: memory before the load");
       - controls the same in every mode: in Survival L / R were the weapon switch, now they reload and the d-pad's left / right
         switches. The pause's Cross takes the lit item (it took the one under the crosshair, which often stands there);
       - the intro (story, then the title) plays once after the start-up pictures, then the menu, which stays. Its world loads
         on a worker while the pictures show (`ViewPrefetch::start`, force);
       - a loading screen between the menu and a game (`loadingBegin` / `loadingWait` in main.cpp): the files are read by a
         worker on another core, the bar stands still only for the last part, the graphics' own;
       - the PC chapter card's scratches: one whole picture, not two halves of different ones; the arcade's date cards in the
         intro as well (`sprite_draw_clipped`);
       - the credits' links larger, no SEGA logo flash after them; the port's version (0.6.0, `HOTD_VITA_PORT_VERSION` in
         CMakeLists.txt) beside the game's; the app is called "House of the Dead";
     - eighth round (on the console, 2026-12-23: "everything works", the ninth round's list came out of it):
       - the menus are drawn straight to the 960 x 544 screen (`hotd::vita::fullView`), the game stays at 736 x 416;
       - the settings' rows and the pause menu are kept as textures, not drawn again every frame;
       - a credits card after the SEGA logo (3 s, any button skips); the main menu stays: no attract, START does nothing there;
       - arcade sound: recordings of the emulated board (`vita/bake_arcade.cpp`, `src/audio/baked_board.cpp`), 231 effects and
         15 songs. The emulation is not in the Vita build any more. A change of the sound source starts clean (all 246
         codes sound the same after four changes as without any);
       - the PC chapter card: its film scratches are sprites of 105-116 pieces, the loader kept 64;
       - the prologue's woman and the door: with the PC models the door covered her as the camera came near; the door's depth is
         pushed back (`view.cpp`, 0x73A / 0x73B);
       - Gallery: one chapter of one source at a time, without the chapter's world; the plain backdrops only (`lean()` in
         `gallery.cpp`). The crash was taken for a lack of memory from reading the code: there was no log of it;
       - Survival: its lines of text were two or three whole pictures cleared, drawn and compared a frame; they are textures made
         again when a line changes (`Hud::drawTextLines`). Not measured on the console: there may be other causes;
     - seventh round (on the console, 2026-12-22: the user loves the new menus; the eighth round's list came out of it) (its menus, 2D layer and prologue checked in pictures of the PC build; the
       two new Cg programs have not been compiled yet, only the console can):
       - the menus are the Vita's own (`src/game/frontend_vita.cpp`; on a PC with `HOTD_VITA_UI=1`): flat, larger, the
         console's buttons in the prompts. Left out: Quit, Co-op, Typing of the Dead, and in the settings the display, mouse,
         keyboard, light gun, gyro, vibration, Steam, update, shortcut and mod rows (`menuVitaRows` is the list of what stays);
       - PC models: programs of their own (`kPcFs` / `kPcCutFs`, the arcade's vertex program), all the texture pages in one
         atlas (and a second one in grey), the models of CREAT1/2.RBH loaded when first drawn;
       - the PC's 2D layer is drawn as textured quads (`Hud::drawPcOps`): composing it on the CPU took 17-90 ms a frame;
       - Curien's room in the prologue: its few models come from the chapter's own source (`GameView::otherWorld`), without a
         second world in memory. With the PC models the room's WORLD5.RBH was read and then dropped; it is kept now;
     - sixth round (on the console, 2026-12-22: "everything is fixed", but the room behind Curien black):
       - black ground, the prologue's room, Curien's shins: all of them use polygon palette entry 583, the one the arcade vertex
         program tested to swap in the Magician's colour (`pal == 583.0 && uI[19].y > 0.5`). 22 models have more than 5% of
         their area in it, and the three the user named are among them. The likely cause is that the console's compiler
         loses the second condition (not proven: the same code is right on the PC). The test is gone: the row to draw is
         always in the uniform, for entry 1023 too;
       - Curien's pictures in the prologue: texture area 12 was in no set of Chapter 1's (Chapter 4's world is not loaded for
         that scene), so he was drawn in the first one. Area 12 is a set of Chapter 1's now (2 MB); the room behind him is
         still not drawn;
       - START in the attract: the menu faded out as it appeared, the ~5 s it took to load counted as idle. A frame over a second
         is not idle time now, and presses made meanwhile are dropped;
       - PC models -> arcade models ran out of memory: the kept view goes before the game is set up when it does not fit the
         new settings, and copro_data (8 MB) is read once, without a copy;
       - the rear touchpad is off (`SDL_HINT_VITA_ENABLE_BACK_TOUCH`); the front screen is still the gun;
     - fifth round (on the console, 2026-12-22: "locked 60 everywhere"; some textures broken; a restart in the same chapter
       takes 0.9 s instead of ~20) (measured before it: in play the GPU's pixels took 12-18 ms, the CPU 8-12):
       - the arcade polygons have programs of their own (`kArcVs` / `kArcFs`, `Renderer::arcItem`): a 52-byte vertex, the
         per-object work on the CPU, three texture reads and almost no arithmetic a pixel, the shades read by the GPU as
         a 4-bit palette texture (`boundAsP4`, the same bytes). Compared on the PC with the lean pair over 180000
         vertices and 290000 pixels: the same culling, light, colours and discards. If one does not compile, the lean
         pair is used (the log says "the arcade polygons' own programs: on / off");
       - no depth clear in the middle of the picture: the sky, the side pieces and the world have a part of the depth range
         each, so the GPU does not shade the sky behind the walls;
       - no Arcade Sort (Draw Depth) on the Vita: these programs do not have it;
       - always the full picture size (`dynres.txt`: by the GPU's time, as in the fourth round);
       - the menu's broken button: vitaGL makes the smaller mip levels wrong for odd widths (from reading its source); the
         menu's layers have none now;
       - loading: files are read 64 KB at a time (newlib: 1 KB), the worker pools use three cores
         (`hardware_concurrency` was 0), the ROM words are not read one lock each, the sound bank is not read again, and
         the world is kept when a game or the attract ends, for the next game in the same chapter. To measure: the
         "start:" and "the menu's art read" lines in `hotd.log`;
     - open: the menus are too small on the console (user, 2026-12-22); the first seconds of a chapter (its card, the
       old 2D path) at ~15 fps;
     - the heap heartbeat in `vita_boot.txt` only with `bigalloc.txt` (it locked malloc once a second).
   - the world fragment shader takes 56 s to compile on the console the first time (then it is in the cache): ship
     the console's compiled programs (`ux0:data/hotd-rewrithe/shaders/`) in the VPK;
   - measured on the console (`vita perf:` in `hotd.log`, once a second: the frame, the GPU's share, the CPU's parts):
     - the whole world fragment program (~24 KB) took 300-500 ms of GPU a frame for 11 draws; the polygons' colour
       alone 1 ms. The lean pair (the default; `wfs_full.txt` / `wfs_flat.txt` in the data folder to compare) does the
       per-polygon work in the vertex program: 0-60 ms. It leaves out Model 2's light table and specular, the filter,
       the colour ramp, the grey look and Rainbow Blood;
     - the CPU now leads: `GameView::draw` 60-315 ms a frame (its GL calls 2-3 ms), split in six parts in the perf line;
     - the HUD composed and uploaded two or three 496 x 384 pictures a frame (~1.5 MB, 20 ms of CPU): now each
       upload of a frame has a texture of its own, sent again only when its picture changed, and the widescreen
       HUD's three pictures (composeSides) are kept while the 2D memory is unchanged, as the single one is;
     - after that the GPU leads (40-60 ms a frame, nearly all the world's fragment program at 10-13K vertices and
       100-125 draws: vertices and texture sizes are not the cost). A program with a `discard` turns off the GPU's
       hidden-surface removal: the lean world program now has a twin without discards (render/gl_vita.cpp, the same
       uniforms sent to both), drawn for the runs of arcade polygons with no see-through shade 15 and no checker
       (now `Renderer::solidFirst`, above; the perf line counts its draws). The
       lean fragment program does less per pixel: the texel's place and repeat from the vertex program, the packed
       shades never unpacked (`GpuSet::luma2`, 512 x 128: the luma by texel byte), the gamma and fade one
       multiply-add. Not yet seen on the console. `wfs_nodiscard.txt` draws everything with the twin (wrong picture:
       see-through texels drawn) to measure; SELECT + L in the game cycles the twin's use (opaque runs / never /
       every arcade draw), logged and in the perf line, to compare in the same place;
     - switches for the frame: `res960.txt` (the screen's size) / `res640.txt` (640 x 352) for the game's picture
       (default 736 x 416), `double.txt` for double buffering (default triple);
     - the loading screen re-uploads a 1058 x 600 layer every frame (430 ms a frame);
   - `nosound.txt` starts muted (no mixer, no sound board) to measure the audio.
5. Controls:
   - the front touch screen as the gun (touch events → SDL's mouse): done;
   - the Vita's buttons next to it (`game/pads.cpp`): done (START continued, log of 2026-12-22);
   - the rear touch pad: off (the user does not want it).
6. 30/60 fps pacing with `sceDisplayGetVcount` (see the `vita-port` skill).
7. Online (SceNet is not started), update checks and desktop shortcuts: left out on the Vita.

## Left out or cut on the Vita (so far)

- Draw Depth "Arcade Sort", the per-pixel key band (creatures have one a polygon), texture packs and debug ids: not in the Cg world shader.
- The CRT filter and VR: not built for the Vita.
- The PC models: no afterimage tint on the Magician (an optional mod).
- 2D sprites: no brown look, no blood colour and no Rainbow Blood on the sprite pages.
- The arcade microtexture and the "Clean Edges" / "Dithered" cuts: the Cg world shader uses the "Smooth" cut.
- The live menu background and its stills: off on the Vita (`HOTD_NO_LIVE_ATTRACT`: a second world ran out of memory).
- Languages: no Chinese, Japanese, Korean, Arabic or Hebrew (Noto Sans the only font).
- The PC Mode extras' portraits: not made on the console; used when they are in `settings/pmportraits_*` (they can be
  copied from a PC install).
