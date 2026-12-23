// The arcade sound board's sounds as plain audio, for the Vita (docs/vita.md; run by vita/repack.py --arcade-sound).
// The board (a 68000 and the SCSP with its effects DSP, src/audio/sound_board.cpp) runs only ~15 times faster than real
// time on a desktop core: far too much for the console. Here each of its sound codes is played once, on the player's PC
// from their own ROMs, and kept:
//   <out>/fx.bin          every effect and voice line (IMA ADPCM, the console holds it in memory; src/audio/baked_board.h)
//   <out>/A010xx.wav      the songs, intro + one loop (repack.py makes them .ogg)
//   <out>/songs.txt       "code frames loop-start(-1: once) gain"
//   bake_arcade <audiocpu.bin> <samples.bin> <out folder> [processes]
#include "audio/baked_board.h"
#include "audio/sound_board.h"
#include "game/jukebox.h"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

namespace {
const std::vector<std::pair<uint32_t, int>> kCues = {
    {
#include "game/cue_map.inc"
    }};
} // namespace
const std::vector<std::pair<uint32_t, int>>& hotd::game::Jukebox::cueMap() { return kCues; }

using hotd::audio::BakedBoard;
using hotd::game::Jukebox;

static std::vector<uint8_t> readAll(const char* p)
{
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

// the lag near L (samples) where the sound after `from` repeats best
static size_t refineLoop(const std::vector<float>& x, size_t from, size_t L)
{
    const size_t frames = x.size() / 2, n = std::min<size_t>(44100, frames - std::min(frames, from + L + 1000));
    if (n < 500) return L;
    double best = -1e30;
    size_t at = L;
    for (int d = -900; d <= 900; ++d) {
        if (int64_t(L) + d < 200) continue;
        const size_t lag = size_t(int64_t(L) + d);
        double c = 0, e = 1e-9;
        for (size_t i = 0; i < n; i += 2) {
            const float a = x[(from + i) * 2] + x[(from + i) * 2 + 1], b = x[(from + i + lag) * 2] + x[(from + i + lag) * 2 + 1];
            c += double(a) * b, e += double(b) * b;
        }
        if (c / std::sqrt(e) > best) best = c / std::sqrt(e), at = lag;
    }
    return at;
}

// the share of the energy above ~10 kHz (a one-pole high pass twice; enough to tell a dull sample from a bright one)
static double bright(const std::vector<float>& x)
{
    double hi = 0, all = 1e-12;
    for (int c = 0; c < 2; ++c)
        for (size_t i = 2; i * 2 + size_t(c) < x.size(); ++i) {
            const double a = x[i * 2 + size_t(c)], b = x[(i - 1) * 2 + size_t(c)], d = x[(i - 2) * 2 + size_t(c)];
            hi += (a - 2 * b + d) * (a - 2 * b + d) / 16, all += a * a;
        }
    return hi / all;
}

static std::vector<float> half(const std::vector<float>& x)   // 44.1 -> 22.05 kHz (a 31-tap windowed sinc)
{
    static double k[31];
    if (k[15] == 0) {
        double s = 0;
        for (int i = 0; i < 31; ++i) {
            const double t = i - 15, w = 0.54 + 0.46 * std::cos(3.14159265358979 * t / 16);
            s += k[i] = (t == 0 ? 0.46 : std::sin(3.14159265358979 * 0.46 * t) / (3.14159265358979 * t)) * w;
        }
        for (double& v : k) v /= s;
    }
    const int64_t n = int64_t(x.size() / 2);
    std::vector<float> y(size_t((n + 1) / 2) * 2);
    for (int64_t i = 0; i * 2 < n; ++i)
        for (int c = 0; c < 2; ++c) {
            double v = 0;
            for (int j = 0; j < 31; ++j)
                if (const int64_t q = i * 2 + j - 15; q >= 0 && q < n) v += k[j] * x[size_t(q) * 2 + size_t(c)];
            y[size_t(i) * 2 + size_t(c)] = float(v);
        }
    return y;
}

int main(int argc, char** argv)
{
    if (argc < 4) {
        std::fprintf(stderr, "bake_arcade <audiocpu.bin> <samples.bin> <out folder> [processes]\n");
        return 2;
    }
    const std::vector<uint8_t> prog = readAll(argv[1]), smp = readAll(argv[2]);
    const std::string out = argv[3];
    const int procs = std::clamp(argc > 4 ? std::atoi(argv[4]) : 4, 1, 64);
    std::vector<std::pair<uint32_t, bool>> codes = Jukebox::arcadeCodes();
    // (0xA014FF: the board's "everything off": no sound)
    std::erase_if(codes, [](const auto& c) { return c.first == 0xA014FF; });
    for (int w = 0; w < procs; ++w) {
        if (fork() != 0) continue;
        hotd::audio::SoundBoard board;   // (one a process: Musashi's state is global)
        std::string err;
        if (!board.load(prog, smp, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            _exit(1);
        }
        std::FILE* fx = std::fopen((out + "/part" + std::to_string(w)).c_str(), "wb");
        std::FILE* songs = std::fopen((out + "/songs" + std::to_string(w)).c_str(), "w");
        if (!fx || !songs) _exit(1);
        for (size_t i = size_t(w); i < codes.size(); i += size_t(procs)) {
            const auto [code, music] = codes[i];
            const Jukebox::ArcadeLength l = Jukebox::measureArcade(board, code, music);
            if (l.length <= 0.02) continue;
            const bool looped = l.loops && l.loop > 0;
            // a sound that goes on with no repeat found: its first minute (a song) / 10 s, then round
            const double loopS = looped ? l.loop : l.loops ? (music ? 60.0 : 8.0) : 0.0, intro = looped ? l.intro : l.loops ? 2.0 : 0.0;
            const size_t want = size_t((l.loops ? intro + 2 * loopS + 1.5 : l.length + 0.02) * 44100);
            board.reset();
            std::vector<float> x(want * 2, 0.0f), z(882);
            // (a second for its program to start: a code sent sooner waits, and the wait would be in the recording)
            for (int k = 0; k < 100; ++k) board.render(z.data(), 441, 0.0f);
            board.command(code);
            for (size_t f = 0; f < want; f += 441) board.render(&x[f * 2], int(std::min<size_t>(441, want - f)), 1.0f);
            int64_t loopStart = -1;
            if (l.loops) {
                const size_t from = size_t((intro + 0.05) * 44100), L = looped ? refineLoop(x, from, size_t(loopS * 44100)) : size_t(loopS * 44100);
                // the loop starts a little into the repeat, its end faded into what comes before its start
                loopStart = int64_t(from);
                const size_t end = from + L, F = std::min<size_t>(441, std::min(from, L / 4));
                for (size_t k = 0; k < F; ++k)
                    for (size_t c = 0; c < 2; ++c) {
                        const float t = float(k + 1) / float(F);
                        x[(end - F + k) * 2 + c] = x[(end - F + k) * 2 + c] * (1 - t) + x[(from - F + k) * 2 + c] * t;
                    }
                x.resize(end * 2);
            }
            float peak = 1e-6f;
            for (float v : x) peak = std::max(peak, std::fabs(v));
            if (!l.loops) {   // (the silence after it: the measured length has the start-up's wait in it)
                size_t n = x.size() / 2;
                while (n > 441 && std::fabs(x[n * 2 - 1]) < peak * 3e-4f && std::fabs(x[n * 2 - 2]) < peak * 3e-4f) --n;
                x.resize(n * 2);
            }
            const float gain = peak / 0.9f;   // (what brings the kept sound back to the board's level)
            for (float& v : x) v /= gain;
            if (music) {
                char name[32];
                std::snprintf(name, sizeof name, "/%06X.wav", unsigned(code));
                std::vector<int16_t> pcm(x.size());
                for (size_t k = 0; k < x.size(); ++k) pcm[k] = int16_t(std::lround(std::clamp(x[k], -1.0f, 1.0f) * 32767));
                const uint32_t bytes = uint32_t(pcm.size() * 2), rate = 44100, brate = 176400, hs = 16, riff = 36 + bytes;
                const uint16_t fmt = 1, ch = 2, align = 4, bits = 16;
                std::FILE* f = std::fopen((out + name).c_str(), "wb");
                if (!f) _exit(1);
                std::fwrite("RIFF", 1, 4, f), std::fwrite(&riff, 4, 1, f), std::fwrite("WAVEfmt ", 1, 8, f), std::fwrite(&hs, 4, 1, f);
                std::fwrite(&fmt, 2, 1, f), std::fwrite(&ch, 2, 1, f), std::fwrite(&rate, 4, 1, f), std::fwrite(&brate, 4, 1, f);
                std::fwrite(&align, 2, 1, f), std::fwrite(&bits, 2, 1, f), std::fwrite("data", 1, 4, f), std::fwrite(&bytes, 4, 1, f);
                std::fwrite(pcm.data(), 2, pcm.size(), f);
                std::fclose(f);
                std::fprintf(songs, "%06X %zu %lld %.6f\n", unsigned(code), x.size() / 2, (long long)loopStart, double(gain));
            } else {
                BakedBoard::Entry e;
                e.code = code, e.gain = gain, e.rate = 44100;
                if (bright(x) < 2e-3 && loopStart < 0) x = half(x), e.rate = 22050;
                double diff = 0, all = 1e-12;
                for (size_t k = 0; k < x.size(); k += 2) diff += double(x[k] - x[k + 1]) * (x[k] - x[k + 1]), all += double(x[k]) * x[k];
                e.channels = diff < 1e-6 * all ? 1 : 2;
                e.frames = uint32_t(x.size() / 2);
                e.loopStart = loopStart < 0 ? 0xFFFFFFFFu : uint32_t(loopStart);
                std::vector<uint8_t> data;
                BakedBoard::encode(x, e, data);
                e.size = uint32_t(data.size());
                std::fwrite(&e, sizeof e, 1, fx);
                std::fwrite(data.data(), 1, data.size(), fx);
            }
        }
        _exit(std::fclose(fx) == 0 && std::fclose(songs) == 0 ? 0 : 1);
    }
    bool ok = true;
    for (int st; wait(&st) > 0;) ok = ok && WIFEXITED(st) && WEXITSTATUS(st) == 0;
    if (!ok) return 1;
    std::vector<BakedBoard::Entry> es;
    std::vector<uint8_t> all;
    std::string songs;
    for (int w = 0; w < procs; ++w) {
        const std::string p = out + "/part" + std::to_string(w), q = out + "/songs" + std::to_string(w);
        const std::vector<uint8_t> d = readAll(p.c_str()), t = readAll(q.c_str());
        for (size_t at = 0; at + sizeof(BakedBoard::Entry) <= d.size();) {
            BakedBoard::Entry e;
            std::memcpy(&e, &d[at], sizeof e);
            at += sizeof e;
            e.offset = uint32_t(all.size());
            all.insert(all.end(), d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + e.size));
            at += e.size;
            es.push_back(e);
        }
        songs.append(t.begin(), t.end());
        std::remove(p.c_str()), std::remove(q.c_str());
    }
    std::ofstream(out + "/songs.txt") << songs;
    std::ofstream f(out + "/fx.bin", std::ios::binary);
    const uint32_t head[4] = {BakedBoard::kMagic, BakedBoard::kVersion, uint32_t(es.size()), uint32_t(all.size())};
    f.write(reinterpret_cast<const char*>(head), sizeof head);
    f.write(reinterpret_cast<const char*>(es.data()), std::streamsize(es.size() * sizeof es[0]));
    f.write(reinterpret_cast<const char*>(all.data()), std::streamsize(all.size()));
    std::printf("arcade sound: %zu effects (%zu KB)\n", es.size(), all.size() / 1024);
    return f.good() ? 0 : 1;
}
