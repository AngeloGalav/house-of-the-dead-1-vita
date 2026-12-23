#include "audio/baked_board.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace hotd::audio {

namespace {

const int kSteps[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
                        130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
                        1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
                        7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
const int kIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

inline void decode(int nibble, int& pred, int& index)
{
    const int st = kSteps[index];
    int d = st >> 3;
    if (nibble & 1) d += st >> 2;
    if (nibble & 2) d += st >> 1;
    if (nibble & 4) d += st;
    pred = std::clamp(nibble & 8 ? pred - d : pred + d, -32768, 32767);
    index = std::clamp(index + kIndex[nibble & 7], 0, 88);
}

inline int encodeOne(int s, int& pred, int& index)
{
    const int st = kSteps[index];
    int d = s - pred, n = 0;
    if (d < 0) n = 8, d = -d;
    if (d >= st) n |= 4, d -= st;
    if (d >= st >> 1) n |= 2, d -= st >> 1;
    if (d >= st >> 2) n |= 1;
    decode(n, pred, index);
    return n;
}

#include "audio/baked_groups.inc"

bool cuts(uint32_t by, uint32_t stopped)
{
    for (const auto& c : kCuts)
        if ((by & 0xFFFF) == c.by && (stopped & 0xFFFF) == c.stopped) return true;
    return false;
}

} // namespace

void BakedBoard::encode(const std::vector<float>& x, Entry& e, std::vector<uint8_t>& out)
{
    int pred[2] = {}, index[2] = {};
    out.assign(e.channels == 2 ? e.frames : (e.frames + 1) / 2, 0);
    for (uint32_t i = 0; i < e.frames; ++i) {
        if (i == e.loopStart)
            for (int c = 0; c < 2; ++c) e.loopPred[c] = int16_t(pred[c]), e.loopIndex[c] = int16_t(index[c]);
        for (uint32_t c = 0; c < e.channels; ++c) {
            const float v = e.channels == 2 ? x[size_t(i) * 2 + c] : (x[size_t(i) * 2] + x[size_t(i) * 2 + 1]) * 0.5f;
            const int n = encodeOne(int(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f)), pred[c], index[c]);
            if (e.channels == 2) out[i] = uint8_t(out[i] | n << (4 * c));
            else out[i / 2] = uint8_t(out[i / 2] | n << (4 * (i & 1)));
        }
    }
}

bool BakedBoard::load(const std::string& dir, std::string& err)
{
    if (loaded()) return true;
    std::FILE* f = std::fopen((dir + "/fx.bin").c_str(), "rb");
    if (!f) {
        err = "no " + dir + "/fx.bin (vita/repack.sh makes the arcade sound)";
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    std::vector<uint8_t> d(size_t(std::max(0L, std::ftell(f))));
    std::fseek(f, 0, SEEK_SET);
    const bool read = std::fread(d.data(), 1, d.size(), f) == d.size();
    std::fclose(f);
    uint32_t h[4] = {};
    if (read && d.size() >= sizeof h) std::memcpy(h, d.data(), sizeof h);
    const size_t table = sizeof h + size_t(h[2]) * sizeof(Entry);
    if (h[0] != kMagic || h[1] != kVersion || h[2] > 4096 || d.size() != table + h[3]) {
        err = dir + "/fx.bin is not whole or of another version: copy it again";
        return false;
    }
    std::vector<Entry> es(h[2]);
    std::memcpy(es.data(), d.data() + sizeof h, es.size() * sizeof(Entry));
    for (const Entry& e : es)
        if (uint64_t(e.offset) + e.size > h[3] || e.channels < 1 || e.channels > 2 || !e.frames || !e.rate ||
            e.size < (e.channels == 2 ? e.frames : (e.frames + 1) / 2) || (e.loopStart != kOnce && e.loopStart >= e.frames)) {
            err = dir + "/fx.bin: a broken entry";
            return false;
        }
    songs_.clear();
    if (std::FILE* s = std::fopen((dir + "/songs.txt").c_str(), "r")) {
        unsigned code = 0;
        unsigned long frames = 0;
        long loop = 0;
        float gain = 0;
        while (std::fscanf(s, "%x %lu %ld %f", &code, &frames, &loop, &gain) == 4)
            songs_.push_back({code, loop, gain});
        std::fclose(s);
    }
    entries_ = std::move(es);
    data_ = std::move(d);
    bytes_ = data_.data() + table;
    return true;
}

const BakedBoard::Song* BakedBoard::song(uint32_t code) const
{
    for (const Song& s : songs_)
        if (s.code == code) return &s;
    return nullptr;
}

bool BakedBoard::stopsSong(uint32_t code)
{
    return (code >= 0xA01000 && code <= 0xA0100E) || code == 0xA00002 || code == 0xA00301 || code == 0xA014FF;
}

void BakedBoard::stop()
{
    for (Voice& v : voices_) v = Voice{};
}

void BakedBoard::command(uint32_t code)
{
    // (everything off; 0xBE5000, sent at a game's start, a chapter's end, a game over, is every sound but the songs:
    // measured on the emulated board, the sounds that go round among them)
    if (code == 0xA014FF || code == 0xBE5000) {
        for (Voice& v : voices_) v.ending = true;
        return;
    }
    if ((code >> 16) != 0xA0) return;   // (another 0xBExxxx: a setting of the board, no sound)
    for (Voice& v : voices_)            // (a code may only stop others: no recording of its own)
        if (v.e && cuts(code, v.e->code)) v.ending = true;
    const Entry* e = nullptr;
    for (const Entry& k : entries_)
        if (k.code == code) { e = &k; break; }
    if (!e) return;
    Voice* to = nullptr;
    for (Voice& v : voices_) {
        // a sound that goes round is there once (two of them would never end)
        if (v.e == e && e->loopStart != kOnce) v.ending = true;
        if (!v.e && !to) to = &v;
    }
    if (!to) {   // (all busy: the oldest)
        to = &voices_[0];
        for (Voice& v : voices_)
            if (v.since < to->since) to = &v;
    }
    *to = Voice{};
    to->e = e;
    to->since = ++started_;
}

// the next kept frame into cur; false at the end
bool BakedBoard::step(Voice& v)
{
    const Entry& e = *v.e;
    if (v.pos >= e.frames) {
        if (e.loopStart == kOnce) return false;
        v.pos = e.loopStart;
        for (int c = 0; c < 2; ++c) v.pred[c] = e.loopPred[c], v.index[c] = e.loopIndex[c];
    }
    const uint8_t* d = bytes_ + e.offset;
    v.prev[0] = v.cur[0], v.prev[1] = v.cur[1];
    if (e.channels == 2) {
        const int b = d[v.pos];
        decode(b & 15, v.pred[0], v.index[0]);
        decode(b >> 4, v.pred[1], v.index[1]);
        v.cur[0] = float(v.pred[0]), v.cur[1] = float(v.pred[1]);
    } else {
        decode((d[v.pos / 2] >> (4 * (v.pos & 1))) & 15, v.pred[0], v.index[0]);
        v.cur[0] = v.cur[1] = float(v.pred[0]);
    }
    ++v.pos;
    return true;
}

void BakedBoard::render(float* out, int frames, float gain)
{
    run_ += uint64_t(std::max(0, frames));
    for (Voice& v : voices_) {
        if (!v.e) continue;
        const float g = gain * v.e->gain / 32768.0f, inc = float(v.e->rate) / 44100.0f;
        for (int i = 0; i < frames; ++i) {
            bool on = true;
            for (v.frac += inc; v.frac > 1.0f && on; v.frac -= 1.0f) on = step(v);
            if (v.ending) v.amp -= 1.0f / 220.0f;   // (5 ms down: no click)
            if (!on || v.amp <= 0) {
                v = Voice{};
                break;
            }
            out[i * 2] += (v.prev[0] + (v.cur[0] - v.prev[0]) * v.frac) * g * v.amp;
            out[i * 2 + 1] += (v.prev[1] + (v.cur[1] - v.prev[1]) * v.frac) * g * v.amp;
        }
    }
}

} // namespace hotd::audio
