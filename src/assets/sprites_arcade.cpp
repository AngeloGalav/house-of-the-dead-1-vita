// The arcade's 2D layer compositor (sprites_arcade.h). UNVERIFIED (teaser): the cell / tile / palette layout is checked
// against the ROM's sprites (tools/sprites_arcade.py draws them: the Chariot's card, the HUD), the window masks and
// the scroll registers follow MAME's System 24 tile chip as far as the game uses them; no MAME frame compared yet.
#include "assets/sprites_arcade.h"

#include "render/gamma.h"

#include <array>
#include <cstring>

namespace hotd::assets {

namespace {
inline uint16_t rd16(const uint8_t* p, uint32_t off) { return uint16_t(p[off] | p[off + 1] << 8); }

// perf (2026-10-21): the same pictures as before, faster (the HUD composed the screen up to seven times a frame, ~1 ms):
// straight into the output (a later layer's pixel replaces an earlier one's; was a second buffer copied at the end),
// each cell's lookups once per run of its pixels instead of per pixel, the gamma from a table, and the widescreen
// side pictures in one pass (each cell's pixels go to the picture of its side, as three separate passes did).
// out[n]: the pictures (kWidth x kHeight x 4, cleared here); side null: everything into out[0]; want >= 0: only the
// cells of that side, into out[0]; want -1: every cell into out[its side] (sides 0..count-1). any[n]: drawn into out[n]
// lines y0 .. y1 - 1 alone are cleared and drawn (Arcade2D::keep; the others composed whole)
void composeInto(const uint8_t* tileRam, const uint8_t* charRam, const uint8_t* palette, bool high, const uint8_t* side,
                 int want, std::vector<uint8_t>* const* out, bool* any, int count, int y0 = 0, int y1 = Arcade2D::kHeight)
{
    constexpr int kWidth = Arcade2D::kWidth, kHeight = Arcade2D::kHeight;
    uint8_t* px[3] = {};
    for (int n = 0; n < count; ++n) {
        out[n]->resize(size_t(kWidth) * kHeight * 4);
        px[n] = out[n]->data();
        std::memset(px[n] + size_t(y0) * kWidth * 4, 0, size_t(y1 - y0) * kWidth * 4);
        any[n] = false;
    }
    // MAME's output: the colour table (taken as linear here), then its gamma max(v - 64, 0) x 255 / 191;
    // checked against MAME snapshots (bullet 189,121,36; life bar 20,0,255). Dark colours become black,
    // and stay opaque (only pen 0 is transparent: title-2, the title logo's dark shading and the
    // figure showed the 3D through, MAME attract_us snap 0058 has them black)
    // bugs4 (#23): the 64 is Video > Black Level (render/gamma.h m2Curve; 64: the table as before), a table per level
    static const auto gms = [] {
        std::array<std::array<uint8_t, 32>, kBlackMax + 1> all{};
        for (int b = 0; b <= kBlackMax; ++b)
            for (uint32_t c5 = 0; c5 < 32; ++c5)
                all[size_t(b)][c5] = uint8_t(m2Curve(int(c5 * 255 / 31), b));
        return all;
    }();
    const std::array<uint8_t, 32>& gm = gms[size_t(blackLevel())];
    for (int layer = 3; layer >= 0; --layer) {
        const uint16_t pri = high ? 0x8000 : 0;
        const uint16_t hs = rd16(tileRam, 0xA000 + 2 * layer), vs = rd16(tileRam, 0xA008 + 2 * layer);
        if (vs & 0x8000)
            continue;   // the layer is off
        const uint32_t map = uint32_t(layer) * 0x2000, mask = layer < 2 ? 0xC000u : 0xD000u;
        const bool window = layer & 1;
        const uint8_t* const sideLayer = side ? side + uint32_t(layer) * 4096 : nullptr;
        for (int sy = y0; sy < y1; ++sy) {
            const int ty = (sy + (vs & 0x1FF)) & 511;
            const uint32_t maskLine = mask + uint32_t(sy) * 8;
            const uint32_t cellRow = uint32_t(ty >> 3) * 64, charRow = uint32_t(ty & 7) * 4;
            const size_t lineAt = size_t(sy) * kWidth * 4;
            // the line's 64 cells once: their output (-1: not drawn), palette and the tile's line (pixels 0-3, 4-7)
            struct CellLine { int to; uint32_t colour; uint16_t words[2]; };
            CellLine cl[64];
            bool lineAny = false;
            for (uint32_t c = 0; c < 64; ++c) {
                const uint32_t ci = cellRow + c;
                const uint16_t cell = rd16(tileRam, map + ci * 2);
                CellLine& e = cl[c];
                e.to = -1;
                if ((cell & 0x8000) == pri) {
                    if (!sideLayer)
                        e.to = 0;
                    else if (want >= 0)
                        e.to = sideLayer[ci] == want ? 0 : -1;
                    else
                        e.to = sideLayer[ci] < count ? int(sideLayer[ci]) : -1;
                }
                if (e.to >= 0) {
                    const uint32_t tile = cell & 0x3FFF;
                    e.colour = (cell >> 7) & 0xFF;
                    e.words[0] = rd16(charRam, tile * 32 + charRow);
                    e.words[1] = rd16(charRam, tile * 32 + charRow + 2);
                    if ((e.words[0] | e.words[1]) == 0)
                        e.to = -1;   // (all pen 0: nothing)
                }
                lineAny |= e.to >= 0;
            }
            if (!lineAny)
                continue;
            for (int cx = 0; cx < 64; ++cx) {
                // the mask is per screen cell column (64 bits a line)
                const int scx = cx;
                if (scx * 8 >= kWidth)
                    break;
                const bool bit = (rd16(tileRam, maskLine + uint32_t(scx >> 4) * 2) >> (15 - (scx & 15))) & 1;
                if (bit != window)
                    continue;
                const int tx0 = (scx * 8 + (hs & 0x1FF)) & 511;
                if (cl[tx0 >> 3].to < 0 && cl[((tx0 + 7) & 511) >> 3].to < 0)
                    continue;   // (the one or two cells under these 8 pixels draw nothing)
                for (int k = 0; k < 8; ++k) {
                    const int sx = scx * 8 + k;
                    const int tx = (sx + (hs & 0x1FF)) & 511;
                    const CellLine& e = cl[tx >> 3];
                    if (e.to < 0)
                        continue;
                    const uint16_t w = e.words[(tx & 7) >> 2];
                    const uint32_t c = (w >> (12 - 4 * (tx & 3))) & 15;
                    if (c == 0)
                        continue;   // pen 0: transparent
                    const uint16_t col = rd16(palette, (e.colour * 16 + c) * 2);
                    uint8_t* const p = px[e.to] + lineAt + size_t(sx) * 4;
                    p[0] = gm[col & 31];
                    p[1] = gm[col >> 5 & 31];
                    p[2] = gm[col >> 10 & 31];
                    p[3] = 255;
                    any[e.to] = true;
                }
            }
        }
    }
}
} // namespace

namespace {
struct Hash {
    // two 32-bit lanes in turn (every step one to one: a single changed word always changes it), 64-bit products being
    // slow on the Vita's 32-bit CPU
    uint32_t a = 0x9E3779B9u, b = 0x7F4A7C15u;
    void word(uint32_t w)
    {
        const uint32_t t = a + w * 0x85EBCA77u;
        a = b, b = ((t << 13) | (t >> 19)) * 0x9E3779B1u;
    }
    uint64_t value() const { return uint64_t(a) << 32 | b; }
    void bytes(const uint8_t* p, size_t n)   // (n a multiple of 4)
    {
        for (size_t i = 0; i < n; i += 4) {
            uint32_t w;
            std::memcpy(&w, p + i, 4);
            word(w);
        }
    }
};
} // namespace

namespace {
// k's pictures of these registers: the bands whose inputs changed drawn again (want, count: composeInto's)
void refresh(Arcade2D::Kept& k, const uint8_t* tileRam, const uint8_t* charRam, const uint8_t* palette, bool high,
             const uint8_t* side, int want, int count)
{
    constexpr int kBands = Arcade2D::kBands;
    static uint32_t stamp = 0;
    uint64_t palHash[256];
    bool palKnown[256] = {};
    const uint16_t pri = high ? 0x8000 : 0;
    std::vector<uint8_t>* out[3] = {&k.pic[0].rgba, &k.pic[1].rgba, &k.pic[2].rgba};
    for (int b = 0; b < kBands; ++b) {
        // what the band's lines are made from: the scroll registers, the cells of its map rows, their sides, tiles and
        // palettes, the window masks, Black Level
        Hash h;
        h.word(uint32_t(blackLevel()));
        for (uint32_t layer = 0; layer < 4; ++layer) {
            const uint16_t hs = rd16(tileRam, 0xA000 + 2 * layer), vs = rd16(tileRam, 0xA008 + 2 * layer);
            h.word(uint32_t(hs) | uint32_t(vs) << 16);
            if (vs & 0x8000)
                continue;
            h.bytes(tileRam + (layer < 2 ? 0xC000u : 0xD000u) + uint32_t(b) * 64, 64);
            const uint32_t first = uint32_t(b * 8) + (vs & 0x1FFu);
            for (uint32_t r = 0; r < ((first & 7) ? 2u : 1u); ++r) {
                const uint32_t row = ((first >> 3) + r) & 63;
                const uint8_t* const cells = tileRam + layer * 0x2000 + row * 0x80;
                h.bytes(cells, 0x80);
                if (side)
                    h.bytes(side + layer * 4096 + row * 64, 64);
                uint32_t last = ~0u;
                for (uint32_t c = 0; c < 64; ++c) {
                    const uint16_t cell = rd16(cells, c * 2);
                    if ((cell & 0x8000) != pri || cell == last)
                        continue;
                    last = cell;
                    h.bytes(charRam + uint32_t(cell & 0x3FFF) * 32, 32);
                    const uint32_t colour = (cell >> 7) & 0xFF;
                    if (!palKnown[colour]) {
                        Hash ph;
                        ph.bytes(palette + colour * 32, 32);
                        palHash[colour] = ph.value(), palKnown[colour] = true;
                    }
                    h.word(uint32_t(palHash[colour])), h.word(uint32_t(palHash[colour] >> 32));
                }
            }
        }
        if (k.valid && k.hash[b] == h.value())
            continue;
        k.hash[b] = h.value();
        bool any[3] = {};
        composeInto(tileRam, charRam, palette, high, side, want, out, any, count, b * 8, b * 8 + 8);
        ++stamp;
        for (int n = 0; n < count; ++n)
            k.pic[n].bandAny[b] = any[n], k.pic[n].stamp[b] = stamp;
    }
    k.valid = true;
    for (int n = 0; n < count; ++n) {
        k.pic[n].any = false;
        for (int b = 0; b < kBands; ++b)
            k.pic[n].any |= k.pic[n].bandAny[b];
    }
}
} // namespace

const Arcade2D::Kept& Arcade2D::keep(const uint8_t* tileRam, const uint8_t* charRam, const uint8_t* palette, bool high,
                                     const uint8_t* side)
{
    static Kept all[4];
    Kept& k = all[(high ? 1 : 0) + (side ? 2 : 0)];
    refresh(k, tileRam, charRam, palette, high, side, side ? -1 : 0, side ? 3 : 1);
    return k;
}

bool Arcade2D::compose(const uint8_t* tileRam, const uint8_t* charRam, const uint8_t* palette, bool high,
                       std::vector<uint8_t>& rgba, const uint8_t* side, int want)
{
    // the last pictures asked for are kept, told apart by where their registers lie and the layers that are on: a screen
    // that composes several a frame (a chapter card's layers, the hit marks, a seat's signs) draws again only the bands
    // that changed (whole pictures every frame: the Vita's 11 fps on the game-over screen)
    struct Entry {
        const uint8_t *tiles = nullptr, *side = nullptr;
        int want = 0, on = 0;
        bool high = false;
        uint64_t used = 0;
        Kept kept;
    };
    static Entry entries[8];
    static uint64_t clock = 0;
    if (!side) want = 0;
    int on = 0;
    for (uint32_t l = 0; l < 4; ++l) on |= (rd16(tileRam, 0xA008 + 2 * l) & 0x8000) ? 0 : 1 << l;
    Entry* e = &entries[0];
    for (Entry& x : entries) {
        if (x.kept.valid && x.tiles == tileRam && x.side == side && x.want == want && x.on == on && x.high == high) {
            e = &x;
            break;
        }
        if (x.used < e->used) e = &x;
    }
    if (e->tiles != tileRam || e->side != side || e->want != want || e->on != on || e->high != high) e->kept.valid = false;
    e->tiles = tileRam, e->side = side, e->want = want, e->on = on, e->high = high, e->used = ++clock;
    refresh(e->kept, tileRam, charRam, palette, high, side, want, 1);
    const Kept::Pic& pic = e->kept.pic[0];
    rgba.resize(size_t(kWidth) * kHeight * 4);
    std::memcpy(rgba.data(), pic.rgba.data(), rgba.size());
    return pic.any;
}

void Arcade2D::composeSides(const uint8_t* tileRam, const uint8_t* charRam, const uint8_t* palette, bool high,
                            const uint8_t* side, std::vector<uint8_t> (&rgba)[3], bool (&any)[3])
{
    const Kept& k = keep(tileRam, charRam, palette, high, side);
    for (int n = 0; n < 3; ++n)
        rgba[n] = k.pic[n].rgba, any[n] = k.pic[n].any;
}

} // namespace hotd::assets
