// The arcade sound board's effects as recordings (vita/bake_arcade.cpp makes them on a PC from the player's ROMs): on
// the Vita they stand in for the emulated board (sound_board.h), which is far too slow there. Each sound code starts its
// recording on a free voice; the rules between codes (which cut which, what stops what) were measured on the emulated
// board, every pair of codes (baked_board.cpp). The songs are music files (Audio plays them as its other tracks).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hotd::audio {

class BakedBoard {
public:
    static constexpr uint32_t kMagic = 0x42534148, kVersion = 1;   // "HASB"
    static constexpr uint32_t kOnce = 0xFFFFFFFFu;   // Entry::loopStart: no loop
    struct Entry {
        uint32_t code = 0, rate = 44100, frames = 0, loopStart = kOnce;
        uint32_t channels = 2, offset = 0, size = 0;
        float gain = 1;                // x the kept samples (-1..1): the board's own level
        int16_t loopPred[2] = {}, loopIndex[2] = {};   // the decoder's state at loopStart
    };
    struct Song { uint32_t code = 0; int64_t loopStart = -1; float gain = 1; };

    // IMA ADPCM, a nibble a channel and frame (stereo: left low, right high; mono: two frames a byte)
    static void encode(const std::vector<float>& stereo, Entry& e, std::vector<uint8_t>& out);

    bool load(const std::string& dir, std::string& err);   // <dir>/fx.bin and songs.txt
    bool loaded() const { return !data_.empty(); }
    const Song* song(uint32_t code) const;   // null: not a song's code
    // what a code does to the song that plays: a song's own code or a stop
    static bool stopsSong(uint32_t code);
    void command(uint32_t code);
    void stop();
    void render(float* out, int frames, float gain);   // adds
    uint64_t samplesRun() const { return run_; }
    void reset() { stop(), run_ = 0; }

private:
    struct Voice {
        const Entry* e = nullptr;
        uint32_t pos = 0;        // the next frame to decode
        int pred[2] = {}, index[2] = {};
        float cur[2] = {}, prev[2] = {};
        float frac = 1;          // the place between prev and cur
        float amp = 1;           // a stopped voice's ramp down
        bool ending = false;
        uint64_t since = 0;
    };
    bool step(Voice& v);
    std::vector<uint8_t> data_;   // the file
    std::vector<Entry> entries_;
    const uint8_t* bytes_ = nullptr;
    std::vector<Song> songs_;
    Voice voices_[28];
    uint64_t run_ = 0, started_ = 0;
};

} // namespace hotd::audio
