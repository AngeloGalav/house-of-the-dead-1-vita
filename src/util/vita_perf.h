// vita (docs/vita.md): where a frame's CPU time goes on the console, in the "vita perf:" line of hotd.log
// (render/gl_vita.cpp sums the scopes and prints them once a second). Elsewhere the scopes are nothing.
#pragma once

#ifdef __vita__
#include <cstdint>

namespace hotd::vitaperf {

enum Slot { Logic, Sound, View, Gl3d, HudUnder, Hud, Menu, Lap0, Lap1, Lap2, Lap3, Lap4, Lap5, HudCells, HudSend, LoopEvents, LoopTicks, LoopDraw, LoopEnd, kSlots };
uint64_t nowUs();
void add(Slot s, uint64_t us);
enum Counter { RomPages, SkinRebuilds, kCounters };
void count(Counter c);
// the sound thread (SDL's audio callback): its time in the mix, the arcade board's part of it, the wait for the mixer's
// lock, and the output frames made; printed as a share of real time (above 100% the output underruns)
void soundThread(uint64_t mixUs, uint64_t boardUs, uint64_t waitUs, uint32_t frames);

struct Scope {
    Slot s;
    uint64_t t0;
    explicit Scope(Slot slot) : s(slot), t0(nowUs()) {}
    ~Scope() { add(s, nowUs() - t0); }
};

} // namespace hotd::vitaperf

#define VITA_PERF_SCOPE(slot) const hotd::vitaperf::Scope vitaPerfScope_(hotd::vitaperf::slot)
// the parts of one function: VITA_PERF_LAPS() at its start, VITA_PERF_LAP(k) at the end of part k (Lap0..Lap5)
#define VITA_PERF_LAPS() uint64_t vitaPerfLap_ = hotd::vitaperf::nowUs()
#define VITA_PERF_LAP(k) do { const uint64_t t_ = hotd::vitaperf::nowUs(); hotd::vitaperf::add(hotd::vitaperf::Lap##k, t_ - vitaPerfLap_); vitaPerfLap_ = t_; } while (0)
// main.cpp's game loop: the time since the mark before goes to the slot (the scopes inside it count there too)
inline uint64_t vitaPerfMark_ = 0;
#define VITA_PERF_MARK(slot) do { const uint64_t t_ = hotd::vitaperf::nowUs(); if (vitaPerfMark_) hotd::vitaperf::add(hotd::vitaperf::slot, t_ - vitaPerfMark_); vitaPerfMark_ = t_; } while (0)
#else
#define VITA_PERF_MARK(slot) ((void)0)
#define VITA_PERF_SCOPE(slot) ((void)0)
#define VITA_PERF_LAPS() ((void)0)
#define VITA_PERF_LAP(k) ((void)0)
#endif
