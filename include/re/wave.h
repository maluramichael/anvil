// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// WAV files with PCM (8 bit unsigned or 16 bit signed) and IMA ADPCM (4 bit, format 0x11), mono or stereo, from 1000
// to 192000 Hz. RIFF/WAVE after Microsoft's "Multimedia Programming Interface and Data Specifications 1.0" (1991), IMA
// ADPCM after the IMA "Recommended Practices" (1992) with Microsoft's block layout: per channel a head of s16 start
// value, u8 step index and u8 0, then per channel in turn 4 bytes with 8 samples, low nibble first. Every error throws
// std::exception. Link anvil::audio.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "re/bytes.h"

namespace re {

enum class WaveCodec : uint16_t { Pcm = 1, ImaAdpcm = 0x11 };

struct WaveFormat {
    WaveCodec codec = WaveCodec::Pcm;
    uint16_t channels = 0;           // 1 or 2
    uint32_t rate = 0;               // samples per second
    uint16_t bits = 0;               // PCM: 8 or 16, IMA: 4
    uint16_t block_align = 0;        // bytes per block (PCM: per frame)
    uint16_t samples_per_block = 1;  // frames per block (IMA: from the fmt extension or from block_align)
};

// A loop of the smpl chunk, in frames, the end included.
struct WaveLoop {
    uint32_t start = 0;
    uint32_t end = 0;
};

// View of a WAV file, the data is not copied: the bytes have to outlive it.
struct WaveInfo {
    WaveFormat format;
    ByteView data;              // content of the data chunk
    uint32_t frames = 0;        // frames that are played
    uint32_t block_frames = 0;  // what the blocks of the data chunk give
    bool has_fact = false;
    uint32_t fact_frames = 0;         // value of the fact chunk, cuts frames if it is smaller than block_frames
    std::vector<std::string> chunks;  // chunk names in file order, for example "fmt ", "fact", "data", "LIST"
    std::vector<WaveLoop> loops;

    double seconds() const { return format.rate ? double(frames) / format.rate : 0.0; }

    // Unknown chunks are skipped. A data chunk longer than the file is cut to it, and a file whose RIFF and data
    // lengths are both 0 (never finished) is read to its end.
    static WaveInfo parse(ByteView riff);
};

// State of one IMA ADPCM channel.
struct ImaState {
    int predictor = 0;
    int index = 0;

    // Decodes one 4 bit code. The index is clamped to 0..88 afterwards.
    int16_t step(unsigned nibble);
};

// Decodes one block (Microsoft layout) into out, interleaved, `channels` values per frame. A shorter last block gives
// fewer frames. A step index above 88 in the head is clamped. Returns the number of frames.
size_t decode_ima_block(ByteView block, uint16_t channels, int16_t* out, size_t max_frames);

// Streaming decoder to interleaved 16 bit (L R L R). The bytes of the WaveInfo have to outlive it.
class WaveDecoder {
public:
    explicit WaveDecoder(WaveInfo info);

    const WaveInfo& info() const { return info_; }
    uint16_t channels() const { return info_.format.channels; }
    uint32_t frames() const { return info_.frames; }
    uint32_t position() const { return pos_; }

    // Writes up to `frames` frames to out and returns their number, 0 at the end.
    size_t read(int16_t* out, size_t frames);
    // Jumps to a frame, past the end means the end.
    void seek(uint32_t frame);
    void rewind() { seek(0); }

private:
    void load_block(uint32_t index);

    WaveInfo info_;
    uint32_t pos_ = 0;
    uint32_t block_index_ = UINT32_MAX;  // the decoded block in block_
    size_t block_count_ = 0;             // frames in block_
    std::vector<int16_t> block_;
};

// A whole sound as signed 16 bit, interleaved.
struct SoundClip {
    uint32_t rate = 0;
    uint16_t channels = 0;
    std::vector<int16_t> samples;

    size_t frames() const { return channels ? samples.size() / channels : 0; }
    double seconds() const { return rate ? double(frames()) / rate : 0.0; }
};

// Reads and decodes a whole file.
std::shared_ptr<const SoundClip> decode_wave(ByteView riff);

// A WAV file with 16 bit PCM from interleaved samples, for tests and tools.
std::vector<uint8_t> encode_wav(const int16_t* samples, size_t frames, uint16_t channels, uint32_t rate);

}  // namespace re
