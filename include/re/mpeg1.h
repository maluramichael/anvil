// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <memory>

#include "re/bytes.h"

namespace re {

struct Mpeg1Picture {
    const uint8_t* rgba = nullptr;  // top to bottom, alpha 255
    int stride = 0;                 // bytes per row, including any padding
    double start_seconds = 0;
};

struct Mpeg1Pcm {
    const int16_t* samples = nullptr;  // interleaved stereo, mono duplicated
    size_t frames = 0;
    double start_seconds = 0;
};

// MPEG-1 program stream with one MPEG-1 video track and optional MPEG-1 Layer II audio.
// Picture and sound can be pulled independently. Times share an origin based on the
// first packet timestamps and advance at the frame and sample rates thereafter.
class Mpeg1Decoder {
public:
    // Copies the elementary streams. Throws std::runtime_error for unsupported or
    // structurally broken input. Use with trusted film assets (see README).
    explicit Mpeg1Decoder(ByteView film);
    ~Mpeg1Decoder();

    int width() const;
    int height() const;
    double frame_rate() const;
    int sample_rate() const;  // 0 if no audio, otherwise output is stereo

    // False at EOF. Output views are valid until the next call for the same track,
    // a rewind, or destruction. The other track's view stays valid.
    bool next_frame(Mpeg1Picture& picture);
    bool next_audio(Mpeg1Pcm& pcm);
    void rewind();

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace re
