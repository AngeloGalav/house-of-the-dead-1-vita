# PS Vita port: status

Last updated: 2026-12-22. **Tests run on the console only** (Vita3K is no longer used).

## In short

The VPK (7.4 MB) builds in Docker and the game runs on a real console: Chapter 1 is playable with sound at 28-52 fps
(2026-12-22). Next: the frame drops, the sky, the touch aim (built, to be tested), then the menus' size.

## How to use it

| Step | Command |
|---|---|
| Build (the Docker image the first time) | `vita/build.sh` → `build-vita/hotd-rewrithe.vpk` |
| Build with vitaGL's checks and GL error log | `vita/build.sh gldebug` → `build-vita-gldebug/hotd-rewrithe.vpk` |
| The data, from the player's files | `vita/repack.sh hotd.zip "<...>.cue"` → `build-vita/data/hotd-rewrithe/` (166 MB) |
| The Cg compiler test homebrew | `vita/build.sh shadertest` → `build-vita-shadertest/shadertest.vpk` |
| Console: address, VPK, data, eboot, logs | `vita/console.sh ip <ip>`, `vpk`, `data`, `install`, `pull` |

On the console:
- `ux0:data/hotd-rewrithe/` holds `hotd.zip`, `pc/` and `pc/Music/`.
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

## To do (in order)

1. **Console:** the attract and the main menu run (out-of-memory fixed); next, the frame rate.
2. Check on screen:
   - which way `gl_FragCoord` (`vglFrag`) goes on the framebuffer and on FBOs;
   - the matrices' order (`mul(v, M)`);
   - the arcade and PC texture atlases.
3. Memory, still to cut (`vita_boot.txt` logs every allocation of 4 MB or more with its caller; the module loads
   0x74000 above the ELF's addresses, so subtract that before `addr2line`):
   - the Gallery still loads every model of a chapter's entries (916 for Chapter 1);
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
     - second round, **built, not yet seen on the console**:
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
   - the Vita pad's mapping (SDL sees a "PSVita Controller");
   - the front touch screen as the gun (touch events → SDL's mouse);
   - the rear touch pad to reload.
6. 30/60 fps pacing with `sceDisplayGetVcount` (see the `vita-port` skill).
7. Online (SceNet is not started), update checks and desktop shortcuts: left out on the Vita.

## Left out or cut on the Vita (so far)

- Draw Depth "Arcade Sort", the per-pixel key band, texture packs and debug ids: not in the Cg world shader.
- The CRT filter and VR: not built for the Vita.
- 2D sprites: no brown look, no blood colour and no Rainbow Blood on the sprite pages.
- The arcade microtexture and the "Clean Edges" / "Dithered" cuts: the Cg world shader uses the "Smooth" cut.
- The live menu background and its stills: off on the Vita (`HOTD_NO_LIVE_ATTRACT`: a second world ran out of memory).
- Languages: no Chinese, Japanese, Korean, Arabic or Hebrew (Noto Sans the only font).
- The PC Mode extras' portraits: not made on the console; used when they are in `settings/pmportraits_*` (they can be
  copied from a PC install).
