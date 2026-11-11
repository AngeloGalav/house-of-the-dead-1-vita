// vita (docs/vita.md): where a frame's CPU time goes on the console, in the "vita perf:" line of hotd.log
// (render/gl_vita.cpp sums the scopes and prints them once a second). Elsewhere the scopes are nothing.
#pragma once

#ifdef __vita__
#include <cstdint>

namespace hotd::vitaperf {

enum Slot { Logic, Sound, View, Gl3d, HudUnder, Hud, Menu, kSlots };
uint64_t nowUs();
void add(Slot s, uint64_t us);

struct Scope {
    Slot s;
    uint64_t t0;
    explicit Scope(Slot slot) : s(slot), t0(nowUs()) {}
    ~Scope() { add(s, nowUs() - t0); }
};

} // namespace hotd::vitaperf

#define VITA_PERF_SCOPE(slot) const hotd::vitaperf::Scope vitaPerfScope_(hotd::vitaperf::slot)
#else
#define VITA_PERF_SCOPE(slot) ((void)0)
#endif
