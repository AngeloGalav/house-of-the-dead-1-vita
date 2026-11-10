// vita (docs/vita.md), the gldebug build alone (vita/build.sh gldebug): vitaGL's heaps watched. Every
// sceClibMspace* call vitaGL makes goes through here (-Wl,--wrap); sceClibPrintf (Vita3K's log) says when two threads
// are in them at once (the mspaces have no lock), when a block is freed that was not handed out or freed twice, and
// the last calls before it.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>

namespace {

std::atomic<int> gInside{0};
std::atomic<int> gWho{0};
std::mutex gMapLock;
std::map<void*, size_t>* gLive = nullptr;   // (newlib's heap: not the mspaces watched)

struct Op {
    const char* what;
    int thread;
    void* ptr;
    size_t size;
    void* caller;
};
Op gLast[32];
unsigned gN = 0;

void note(const char* what, void* p, size_t n, void* caller)
{
    if (n >= 4096 || what[0] == 'f') sceClibPrintf("vita mspace: %s %p %u from %p\n", what, p, unsigned(n), caller);
    std::lock_guard<std::mutex> l(gMapLock);
    gLast[gN++ % 32] = Op{what, sceKernelGetThreadId(), p, n, caller};
}

void dump(const char* why)
{
    sceClibPrintf("vita mspace: %s; the last calls:\n", why);
    for (unsigned i = gN > 32 ? gN - 32 : 0; i < gN; ++i) {
        const Op& o = gLast[i % 32];
        sceClibPrintf("  %s thread 0x%x ptr %p size %u from %p\n", o.what, o.thread, o.ptr, unsigned(o.size), o.caller);
    }
}

struct Enter {
    explicit Enter(const char* what)
    {
        const int me = sceKernelGetThreadId();
        if (gInside.fetch_add(1) > 0 && gWho.load() != me)
            sceClibPrintf("vita mspace: %s on thread 0x%x while thread 0x%x is in another call (no lock!)\n", what, me,
                          gWho.load());
        gWho = me;
    }
    ~Enter() { gInside.fetch_sub(1); }
};

void track(void* p, size_t n)
{
    if (!p) return;
    std::lock_guard<std::mutex> l(gMapLock);
    if (!gLive) gLive = new std::map<void*, size_t>;
    (*gLive)[p] = n;
}

bool untrack(void* p, const char* what, void* caller)
{
    if (!p) return true;
    std::lock_guard<std::mutex> l(gMapLock);
    if (!gLive || !gLive->erase(p)) {
        sceClibPrintf("vita mspace: %s of %p from %p: not a live block (freed twice, or never handed out)\n", what, p,
                      caller);
        return false;
    }
    return true;
}

} // namespace

extern "C" {
void* __real_sceClibMspaceMalloc(void* m, size_t n);
void* __real_sceClibMspaceMemalign(void* m, size_t a, size_t n);
void* __real_sceClibMspaceCalloc(void* m, size_t a, size_t b);
void* __real_sceClibMspaceRealloc(void* m, void* p, size_t n);
void __real_sceClibMspaceFree(void* m, void* p);

void* __wrap_sceClibMspaceMalloc(void* m, size_t n)
{
    Enter e("malloc");
    void* p = __real_sceClibMspaceMalloc(m, n);
    note("malloc", p, n, __builtin_return_address(0));
    track(p, n);
    return p;
}

void* __wrap_sceClibMspaceMemalign(void* m, size_t a, size_t n)
{
    Enter e("memalign");
    note("memalign>", nullptr, n, __builtin_return_address(0));
    void* p = __real_sceClibMspaceMemalign(m, a, n);
    note("memalign", p, n, __builtin_return_address(0));
    track(p, n);
    return p;
}

void* __wrap_sceClibMspaceCalloc(void* m, size_t a, size_t b)
{
    Enter e("calloc");
    void* p = __real_sceClibMspaceCalloc(m, a, b);
    note("calloc", p, a * b, __builtin_return_address(0));
    track(p, a * b);
    return p;
}

void* __wrap_sceClibMspaceRealloc(void* m, void* q, size_t n)
{
    Enter e("realloc");
    if (q && !untrack(q, "realloc", __builtin_return_address(0))) dump("a bad realloc");
    void* p = __real_sceClibMspaceRealloc(m, q, n);
    note("realloc", p, n, __builtin_return_address(0));
    track(p ? p : q, n);
    return p;
}

void __wrap_sceClibMspaceFree(void* m, void* p)
{
    Enter e("free");
    note("free", p, 0, __builtin_return_address(0));
    if (!untrack(p, "free", __builtin_return_address(0))) {
        dump("a bad free (not done)");
        return;
    }
    __real_sceClibMspaceFree(m, p);
}
}
