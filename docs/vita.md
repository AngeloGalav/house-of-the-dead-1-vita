# The PS Vita port

How the Vita build is laid out and how to work on it with a console. To build and install it, see the
[README](../README.md#install); for what works, what is open and what was measured, [STATUS.md](../STATUS.md).

## Layout

| Where | What |
|---|---|
| `vita/Dockerfile`, `vita/build.sh` | The toolchain (VitaSDK and vitaGL pinned) and the build |
| `vita/repack.sh`, `vita/repack.py` | The data folder from the player's own files |
| `vita/bake_arcade.cpp` | Records the arcade sound board while repacking (`arcade_snd/`); `src/audio/baked_board.*` plays it |
| `vita/console.sh` | The console over FTP |
| `vita/make_livearea.py`, `vita/sce_sys/` | The home screen's pictures |
| `src/util/vita_app.*` | Start-up, clocks, heap, logs, the touch pointer, the picture's size |
| `src/util/vita_perf.h` | The performance log |
| `src/render/gl_vita.cpp`, `src/render/vita_shaders.*` | OpenGL on vitaGL, and the Cg shaders |
| `src/game/frontend_vita.cpp` | The Vita's menus and loading screen |

The port's version is `HOTD_VITA_PORT_VERSION` in `CMakeLists.txt`.

Memory is the tight part: the newlib heap is 240 MB and breaks into pieces during a game, so one large allocation can
fail with 80 MB free. Read big files in parts, and reuse buffers.

## On the console

`vita/console.sh` needs FTP on the console: VitaShell (SELECT) or the vitacompanion plugin. `ip <address>` stores its
address once.

- `install` replaces only `eboot.bin`: enough for a change of code.
- `vpk` uploads the whole package to `ux0:data/`, to be installed in VitaShell: needed for a new name, icon, LiveArea or
  `data/` folder.
- `pull` fetches the logs to `build-vita/logs/`, `shot` the newest screenshots.

If an upload stops moving, end it and start it again; it leaves a cut file on the console until then.

### Logs, in `ux0:data/hotd-rewrithe/`

| File | What |
|---|---|
| `vita_boot.txt` | The start-up's steps, allocations of 4 MB or more, out of memory, uncaught exceptions |
| `settings/hotd.log` | The game's log, with a `vita perf:` line a second |
| `settings/crash-*.txt` | The end of a log of a run that stopped |
| `stderr.txt`, `stdout.txt` | What was printed outside the log |

### Switches

An empty file of this name in `ux0:data/hotd-rewrithe/` is read at the start (`vita/console.sh flag <name>`, `unflag`, `flags`).

| File | What it does |
|---|---|
| `res960.txt`, `res640.txt` | The game drawn at 960 x 544 or 640 x 352 (default 736 x 416) |
| `dynres.txt` | The picture's size follows the GPU's time |
| `double.txt` | Double buffering (default triple) |
| `filter.txt` | The arcade's texture filter (very slow) |
| `wfs_full.txt`, `wfs_flat.txt`, `wfs_nodiscard.txt` | Other world shaders, to compare |
| `nokeyband.txt` | The creatures without the arcade's polygon order (parts show through each other), to compare |
| `gputime.txt` | Logs the GPU's own time |
| `bigalloc.txt` | Logs allocations of 128 KB or more, and the heap in use |
| `gxmrings0.txt` | vitaGL's default buffer sizes |
| `nosound.txt` | No audio, to measure without it |

In the game, SELECT + R switches between steady 30 fps and up to 60, and SELECT + L compares the world shader's versions.

## The Gallery

The Gallery's buttons: L / R the category, up / down the entry, left / right its motion, Cross play or pause, Square nearer
(twice, then the first view), Triangle the settings (L / R their page, up / down a row, left / right its value), START hides
the page, Circle back; the right stick turns the model, the left one moves it.

## Testing on a PC

A desktop build with `HOTD_VITA_UI=1` has the Vita's menus and buttons, and `HOTD_GALLERY_LEAN=1` the Vita's Gallery
loading. `HOTD_KEYS="<loop>:pad=on;<loop>:pad=a;<loop>:shot=<name>;<loop>:quit"` plays a scripted pad and takes pictures;
`HOTD_LOADING_SHOT=<prefix>` saves the loading screen. `--draw-depth buffer` with `HOTD_KEY_BAND_FLAT=1` draws the
creatures' depths as the Vita does, `HOTD_UPLOAD_STRIPS=1` and `HOTD_PC_2D_QUADS=1` its 2D. Memory, speed and the Cg shaders can only be tested on the console.
