// vita (docs/vita.md): the PS Vita's start-up. Built on the Vita alone (CMakeLists.txt), linked with -Wl,--wrap=main
// and the SDL window wraps below, so main.cpp stays as it is.
//
//   ux0:data/hotd-rewrithe/       the player's files (vita/repack.sh makes the folder)
//     hotd.zip                    the arcade ROMs
//     pc/                         the 1998 PC game's files (pc/Music/TrackNN.ogg: the CD music)
//     settings/                   made by the game: launcher.ini, scores, hotd.log, the ROM regions
//     shaders/                    the compiled Cg programs (render/gl_vita.cpp)
//   app0:data/                    the game's own data/ folder (fonts, menu pictures, languages), in the VPK
#include "render/vita_shaders.h"

#include <SDL3/SDL.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/rtc.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <malloc.h>
#include <pthread.h>
#include <new>
#include <string>
#include <vector>

// newlib's heap for the game (its ROM regions, the PC files, the worlds); vitaGL's textures and buffers come from its
// own memory blocks on top. A console (ATTRIBUTE2=12) had 347 MB of user RAM: with 160 MB of heap, 187 MB were free
// after it (vita_boot.txt logs it), so 240 MB leaves ~107 MB for vitaGL's RAM pool next to its 112 MB of VRAM. (The
// earlier "300 MB does not start" was the RWE text segment: vita/pad.ld.)
extern "C" {
__attribute__((used)) int _newlib_heap_size_user = 240 * 1024 * 1024;
}

namespace {

constexpr const char* kData = "ux0:data/hotd-rewrithe";

// ux0:data/hotd-rewrithe/vita_boot.txt: the start-up's steps before the game's own hotd.log opens, and how it ended
// (an exception's message too); every line flushed, so a crash still leaves it
FILE* gBoot = nullptr;
void boot(const char* fmt, ...)
{
    if (!gBoot) return;
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    std::fputs(line, gBoot);
    std::fputc('\n', gBoot);
    std::fflush(gBoot);
    sceClibPrintf("boot: %s\n", line);   // (Vita3K's own log too: its file writes are lost when it crashes)
}

bool exists(const std::string& p)
{
    SceIoStat st;
    return sceIoGetstat(p.c_str(), &st) >= 0;
}


struct Start {
    int argc;
    char** argv;
    int result = 0;
};

} // namespace

extern "C" int __real_main(int argc, char* argv[]);

namespace {

int gameThread(SceSize, void* arg)
{
    Start* s = *static_cast<Start**>(arg);
    boot("game thread: main starts");
    try {
        s->result = __real_main(s->argc, s->argv);
        boot("main returned %d", s->result);
    } catch (const std::exception& e) {
        boot("UNCAUGHT EXCEPTION: %s", e.what());
        SDL_Log("vita: uncaught exception: %s", e.what());
        s->result = 1;
    } catch (...) {
        boot("UNCAUGHT EXCEPTION (not a std::exception)");
        s->result = 1;
    }
    return 0;
}

} // namespace

extern "C" int __wrap_main(int argc, char* argv[])
{
    // the clocks at their highest (the defaults are lower)
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);

    sceIoMkdir(kData, 0777);
    sceIoMkdir((std::string(kData) + "/settings").c_str(), 0777);
    gBoot = std::fopen((std::string(kData) + "/vita_boot.txt").c_str(), "w");
    // the game's printf / fprintf(stderr) lines (not in hotd.log) into a file of their own
    std::freopen((std::string(kData) + "/stdout.txt").c_str(), "w", stdout);
    std::freopen((std::string(kData) + "/stderr.txt").c_str(), "w", stderr);
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    boot("HOTD ReWrithe for the Vita: start-up");
    {
        SceKernelFreeMemorySizeInfo fm{};
        fm.size = sizeof fm;
        if (sceKernelGetFreeMemorySize(&fm) >= 0)
            boot("memory: heap %u MB; free after it: %u MB RAM, %u MB VRAM, %u MB phycont", unsigned(_newlib_heap_size_user >> 20),
                 unsigned(fm.size_user >> 20), unsigned(fm.size_cdram >> 20), unsigned(fm.size_phycont >> 20));
    }
    // the rear touchpad off: SDL gives its touches as the mouse too, so a finger on the console's back aimed and shot
    // (user, round 5: "not use the touchpad for anything"). The screen's own touch stays the gun
    SDL_SetHint(SDL_HINT_VITA_ENABLE_BACK_TOUCH, "0");
    SDL_setenv_unsafe("HOTD_PREF_DIR", (std::string(kData) + "/settings/").c_str(), 1);
    // no next chapter's world loaded ahead on a worker (main.cpp ViewPrefetch): in the menu it held Chapter 1's world
    // next to the menu's (out of memory on a console)
    SDL_setenv_unsafe("HOTD_NO_VIEW_PREFETCH", "1", 1);
    // no second stage's world for the attract (GameView::ensureExtra / prefetchExtra: Chapter 4's beside Chapter 1's ran
    // out of memory on a console); those scenes are drawn without it
    SDL_setenv_unsafe("HOTD_NO_EXTRA_STAGE", "1", 1);
    // no live attract behind the menu (main.cpp liveFrame: a second view and world, also run unseen for the backdrop's
    // stills): opening the menu from the attract ran out of memory on a console
    SDL_setenv_unsafe("HOTD_NO_LIVE_ATTRACT", "1", 1);
    // the arcade texture filter (Model 2's bilinear and mip levels, 8 texel reads a pixel in the Cg world shader): off
    // on the console, the GPU took 450 ms a frame on the attract with it; ux0:data/hotd-rewrithe/filter.txt turns it on
    if (exists(std::string(kData) + "/filter.txt")) SDL_setenv_unsafe("HOTD_VITA_FILTER", "1", 1);
    // the world's fragment program (render/vita_shaders.cpp): lean by default; wfs_full.txt the whole one, wfs_flat.txt
    // the polygons' colours alone (to measure)
    if (exists(std::string(kData) + "/wfs_full.txt")) SDL_setenv_unsafe("HOTD_VITA_WFS", "full", 1);
    else if (exists(std::string(kData) + "/wfs_flat.txt")) SDL_setenv_unsafe("HOTD_VITA_WFS", "flat", 1);
    else if (exists(std::string(kData) + "/wfs_nodiscard.txt")) SDL_setenv_unsafe("HOTD_VITA_WFS", "nodiscard", 1);
    boot("world fragment program: %s", std::getenv("HOTD_VITA_WFS") ? std::getenv("HOTD_VITA_WFS") : "lean");
    boot("the game's picture: %d x %d", hotd::vita::viewW(), hotd::vita::viewH());
    // nokeyband.txt: the models' polygons at their own depth, not drawn to the arcade's sort (vita_shaders.cpp kArcVs)
    if (exists(std::string(kData) + "/nokeyband.txt")) SDL_setenv_unsafe("HOTD_NO_KEY_BAND", "1", 1);
    boot("arcade texture filter: %s", std::getenv("HOTD_VITA_FILTER") ? "on (filter.txt)" : "off");

    // the arguments a desktop shortcut would give: the game's own data, the player's files when they are there
    static std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(argv[i] ? argv[i] : "");
    if (args.empty()) args.push_back("hotd");
    args.insert(args.end(), {"--root", "app0:", "--fullscreen"});
    if (exists(std::string(kData) + "/hotd.zip")) args.insert(args.end(), {"--arcade", std::string(kData) + "/hotd.zip"});
    if (exists(std::string(kData) + "/pc")) args.insert(args.end(), {"--pc", std::string(kData) + "/pc"});
    // nosound.txt: no audio device (--mute): no mixing, no arcade sound board (the 68000 and the SCSP run in the
    // mixer), no music decoding; the sounds are still loaded (to measure what the audio costs)
    if (exists(std::string(kData) + "/nosound.txt")) args.push_back("--mute");
    static std::vector<char*> argvOut;
    for (std::string& a : args) argvOut.push_back(a.data()), boot("  arg: %s", a.c_str());
    boot("arcade ROMs %s, PC files %s", exists(std::string(kData) + "/hotd.zip") ? "found" : "MISSING",
         exists(std::string(kData) + "/pc/THOTD.EXE") ? "found" : "MISSING");
    argvOut.push_back(nullptr);

    // the addresses in this log (callers of big allocations) are the loaded module's: this function's address against
    // its ELF symbol (arm-vita-eabi-nm build-vita/hotd | grep __wrap_main) gives the offset to subtract for addr2line
    boot("code: __wrap_main at %p", reinterpret_cast<void*>(&__wrap_main));
    // bigalloc.txt there: a heartbeat: the heap in use once a second while it changes (which part of the start-up takes the memory, against
    // hotd.log's times)
    // (only then: mallinfo walks the whole heap with malloc locked, and the game waits for it)
    if (exists(std::string(kData) + "/bigalloc.txt"))
    sceKernelStartThread(sceKernelCreateThread("heapbeat", [](SceSize, void*) -> int {
        unsigned last = ~0u;
        for (;;) {
            const unsigned mb = unsigned(mallinfo().uordblks >> 20);
            if (mb != last) {
                SceDateTime t{};
                sceRtcGetCurrentClockLocalTime(&t);
                boot("%02d:%02d:%02d heap in use %u MB", t.hour, t.minute, t.second, mb);
                last = mb;
            }
            sceKernelDelayThread(1000 * 1000);
        }
        return 0;
    }, 0x10000100, 16 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_2, nullptr), 0, nullptr);
    // the game on its own thread with a large stack (the main thread's is small; the game has big locals), on the
    // first core; its workers float on the others
    static Start start{int(args.size()), argvOut.data()};
    Start* sp = &start;
    const SceUID th = sceKernelCreateThread("hotd", gameThread, 0x10000100, 4 * 1024 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_0, nullptr);
    boot("game thread: %s", th < 0 ? "could not be made" : "started (4 MB stack)");
    if (th < 0) return __real_main(start.argc, start.argv);
    sceKernelStartThread(th, sizeof sp, &sp);
    sceKernelWaitThreadEnd(th, nullptr, nullptr);
    boot("the end (%d)", start.result);
    sceKernelExitProcess(start.result);
    return start.result;
}

// ---- threads: std::thread / std::async workers get a 1 MB stack -------------------------------------------------
// (the VitaSDK's pthreads give a thread made without attributes a small stack: a worker reading a PNG, 64 KB of buffer
// on its stack, crashed the console with stop reason 0x10006 in SceLibKernel)
extern "C" int __real_pthread_create(pthread_t* t, const pthread_attr_t* attr, void* (*fn)(void*), void* arg);
extern "C" int __wrap_pthread_create(pthread_t* t, const pthread_attr_t* attr, void* (*fn)(void*), void* arg)
{
    constexpr size_t kStack = 1024 * 1024;
    if (attr) {
        size_t have = 0;
        if (pthread_attr_getstacksize(attr, &have) == 0 && have >= kStack) return __real_pthread_create(t, attr, fn, arg);
        pthread_attr_t a = *attr;
        pthread_attr_setstacksize(&a, kStack);
        return __real_pthread_create(t, &a, fn, arg);
    }
    pthread_attr_t a;
    pthread_attr_init(&a);
    static bool told = false;
    if (!told) {
        size_t def = 0;
        pthread_attr_getstacksize(&a, &def);
        boot("threads: the pthreads' default stack %u KB; the workers get %u KB", unsigned(def >> 10), unsigned(kStack >> 10));
        told = true;
    }
    pthread_attr_setstacksize(&a, kStack);
    const int r = __real_pthread_create(t, &a, fn, arg);
    pthread_attr_destroy(&a);
    return r;
}

namespace hotd::vita { bool (*giveBackMemory)() = nullptr; }

// std::thread::hardware_concurrency(): 0 in the VitaSDK, so every worker pool of the game (the decal layers of a stage's
// models, the menu's drawing, the PC sprites) worked on one core. The three a game has
extern "C" unsigned __wrap__ZNSt6thread20hardware_concurrencyEv() { return 3; }

// newlib fills even a large fread through the file's buffer, 1 KB at a time: a call to the system for each, ~3 MB/s from
// the card, and THOTD.EXE alone (8.8 MB) is read several times on the way into a game. 64 KB a call instead
extern "C" FILE* __real_fopen(const char* path, const char* mode);
extern "C" FILE* __wrap_fopen(const char* path, const char* mode)
{
    FILE* f = __real_fopen(path, mode);
    if (f && mode && mode[0] == 'r') setvbuf(f, nullptr, _IOFBF, 64 * 1024);
    return f;
}

// ---- memory: an allocation that fails says how much it asked for and how much was in use (vita_boot.txt) ---------

namespace {
// ux0:data/hotd-rewrithe/bigalloc.txt there: every allocation of 1 MB or more with its caller (for addr2line)
int gBigLog = -1;
__attribute__((noinline)) void* allocOrThrow(size_t n, void* caller)
{
    if (gBigLog < 0) {   // (no std::string here: it would allocate, and come back here)
        gBigLog = 0;
        SceIoStat st;
        gBigLog = sceIoGetstat("ux0:data/hotd-rewrithe/bigalloc.txt", &st) >= 0 ? 1 : 0;
    }
    // (every one of 4 MB or more always: few, and they say who holds the memory)
    if ((gBigLog == 1 && n >= (128u << 10)) || n >= (4u << 20))
        boot("alloc %u KB from %p (in use %u MB)", unsigned(n >> 10), caller, unsigned(mallinfo().uordblks >> 20));
    if (void* p = std::malloc(n ? n : 1)) return p;
    const struct mallinfo mi = mallinfo();
    boot("OUT OF MEMORY: an allocation of %u bytes from %p failed; %u bytes in use, %u free in the heap (%u MB)",
         unsigned(n), caller, unsigned(mi.uordblks), unsigned(mi.fordblks), unsigned(_newlib_heap_size_user >> 20));
    SDL_Log("vita: OUT OF MEMORY: %u bytes asked, %u in use", unsigned(n), unsigned(mi.uordblks));
    throw std::bad_alloc();
}
} // namespace

extern "C" {
void* __real_malloc(size_t n);
void* __real_realloc(void* p, size_t n);
void* __real_calloc(size_t a, size_t b);
void* __real_memalign(size_t a, size_t n);
void bigLog(const char* what, size_t n, void* caller, void* p)
{
    if ((gBigLog == 1 && n >= (128u << 10)) || n >= (4u << 20))
        boot("%s %u KB from %p (in use %u MB)%s", what, unsigned(n >> 10), caller, unsigned(mallinfo().uordblks >> 20),
             p ? "" : " FAILED");
}
// an allocation that failed is tried again after the game gave back what it only holds for speed (the ROM regions,
// assets/arcade_loader.cpp); a reader that was under way lets go of its memory within some milliseconds
} // extern "C"
template <class F> void* orGiveBack(size_t n, F&& again)
{
    if (n == 0 || !hotd::vita::giveBackMemory) return nullptr;
    void* p = nullptr;
    for (int i = 0; i < 10 && !p; ++i) {
        const bool gave = hotd::vita::giveBackMemory();
        p = again();
        if (!p && !gave) sceKernelDelayThread(10000);
    }
    boot("the heap was short of %u KB in one piece: the ROM regions given back, %s", unsigned(n >> 10), p ? "found" : "NOT found");
    return p;
}
extern "C" {
void* __wrap_realloc(void* q, size_t n)
{
    void* p = __real_realloc(q, n);
    if (!p) p = orGiveBack(n, [&] { return __real_realloc(q, n); });
    bigLog("realloc", n, __builtin_return_address(0), p);
    return p;
}
void* __wrap_calloc(size_t a, size_t b)
{
    void* p = __real_calloc(a, b);
    if (!p) p = orGiveBack(a * b, [&] { return __real_calloc(a, b); });
    bigLog("calloc", a * b, __builtin_return_address(0), p);
    return p;
}
void* __wrap_memalign(size_t a, size_t n)
{
    void* p = __real_memalign(a, n);
    if (!p) p = orGiveBack(n, [&] { return __real_memalign(a, n); });
    bigLog("memalign", n, __builtin_return_address(0), p);
    return p;
}
void* __wrap_malloc(size_t n)
{
    void* p = __real_malloc(n);
    if (!p) p = orGiveBack(n, [&] { return __real_malloc(n); });
    if ((gBigLog == 1 && n >= (128u << 10)) || n >= (4u << 20))
        boot("malloc %u KB from %p (in use %u MB)%s", unsigned(n >> 10), __builtin_return_address(0),
             unsigned(mallinfo().uordblks >> 20), p ? "" : " FAILED");
    return p;
}
}

void* operator new(size_t n) { return allocOrThrow(n, __builtin_return_address(0)); }
void* operator new[](size_t n) { return allocOrThrow(n, __builtin_return_address(0)); }
void* operator new(size_t n, const std::nothrow_t&) noexcept { return std::malloc(n ? n : 1); }
void* operator new[](size_t n, const std::nothrow_t&) noexcept { return std::malloc(n ? n : 1); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }

// ---- the environment ---------------------------------------------------------------------------------------------
// the game asks for its debugging switches (HOTD_*) hundreds of times a frame, some per model; newlib's getenv takes a
// lock each time. The variables are only set by the menus' and the start-up's code on the game's thread, never while a
// worker reads them (as before: a pointer newlib gave out was not guarded either)
extern "C" char** environ;
extern "C" char* __wrap_getenv(const char* name)
{
    if (!name || !environ) return nullptr;
    for (char** e = environ; *e; ++e) {
        const char *a = *e, *b = name;
        while (*b && *a == *b) ++a, ++b;
        if (!*b && *a == '=') return *e + (a - *e) + 1;
    }
    return nullptr;
}

// ---- the window: the screen, 960 x 544, without SDL's OpenGL (render/gl_vita.cpp has vitaGL's) -------------------

extern "C" {

SDL_Window* __real_SDL_CreateWindow(const char* title, int w, int h, SDL_WindowFlags flags);
SDL_Window* __wrap_SDL_CreateWindow(const char* title, int, int, SDL_WindowFlags flags)
{
    flags &= ~(SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
    return __real_SDL_CreateWindow(title, 960, 544, flags | SDL_WINDOW_FULLSCREEN);
}

bool __wrap_SDL_GetWindowSizeInPixels(SDL_Window*, int* w, int* h)
{
    if (w) *w = hotd::vita::viewW();
    if (h) *h = hotd::vita::viewH();
    return true;
}

bool __wrap_SDL_GetWindowSize(SDL_Window*, int* w, int* h)
{
    if (w) *w = hotd::vita::viewW();
    if (h) *h = hotd::vita::viewH();
    return true;
}

// the pointer (the front touch screen as SDL's mouse): SDL gives it in its own window's 960 x 544, the game reads it
// as a point of the picture (SDL_GetWindowSize above, 736 x 416): the sight was right and below of the finger, more so
// the further from the top left corner
bool __real_SDL_GetWindowSize(SDL_Window* window, int* w, int* h);
static void pointerScale(float& kx, float& ky)
{
    static int w = 0, h = 0;
    if (w <= 0 || h <= 0) {
        int n = 0;
        SDL_Window** all = SDL_GetWindows(&n);
        if (all && n > 0) __real_SDL_GetWindowSize(all[0], &w, &h);
        SDL_free(all);
        if (w <= 0 || h <= 0) w = 960, h = 544;
        SDL_Log("vita: the pointer: SDL's window %d x %d, the picture %d x %d", w, h, hotd::vita::viewW(), hotd::vita::viewH());
    }
    kx = float(hotd::vita::viewW()) / float(w), ky = float(hotd::vita::viewH()) / float(h);
}
bool __real_SDL_PollEvent(SDL_Event* e);
bool __wrap_SDL_PollEvent(SDL_Event* e)
{
    if (!__real_SDL_PollEvent(e)) return false;
    if (!e) return true;
    float kx = 1.0f, ky = 1.0f;
    switch (e->type) {
    case SDL_EVENT_MOUSE_MOTION:
        pointerScale(kx, ky);
        e->motion.x *= kx, e->motion.y *= ky, e->motion.xrel *= kx, e->motion.yrel *= ky;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        pointerScale(kx, ky);
        e->button.x *= kx, e->button.y *= ky;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        pointerScale(kx, ky);
        e->wheel.mouse_x *= kx, e->wheel.mouse_y *= ky;
        break;
    default:
        break;
    }
    return true;
}
SDL_MouseButtonFlags __real_SDL_GetMouseState(float* x, float* y);
SDL_MouseButtonFlags __wrap_SDL_GetMouseState(float* x, float* y)
{
    const SDL_MouseButtonFlags b = __real_SDL_GetMouseState(x, y);
    float kx, ky;
    pointerScale(kx, ky);
    if (x) *x *= kx;
    if (y) *y *= ky;
    return b;
}
void __real_SDL_WarpMouseInWindow(SDL_Window* window, float x, float y);
void __wrap_SDL_WarpMouseInWindow(SDL_Window* window, float x, float y)
{
    float kx, ky;
    pointerScale(kx, ky);
    __real_SDL_WarpMouseInWindow(window, x / kx, y / ky);
}

} // extern "C"

// ---- the game's picture size (render/vita_shaders.h) ---------------------------------------------------------------
namespace {
int gViewW = 0, gViewH = 0;
void viewPick()
{
    if (gViewW) return;
    SceIoStat st;
    // 736 x 416 (multiples of 32, the screen's shape): the GPU's time went with the pixels on the console;
    // res960.txt the screen's size, res640.txt 640 x 352 (to measure)
    if (sceIoGetstat("ux0:data/hotd-rewrithe/res960.txt", &st) >= 0) gViewW = 960, gViewH = 544;
    else if (sceIoGetstat("ux0:data/hotd-rewrithe/res640.txt", &st) >= 0) gViewW = 640, gViewH = 352;
    else gViewW = 736, gViewH = 416;
}
} // namespace
int hotd::vita::viewW() { viewPick(); return gViewW; }
int hotd::vita::viewH() { viewPick(); return gViewH; }
void hotd::vita::setViewSize(int w, int h) { gViewW = w, gViewH = h; }
