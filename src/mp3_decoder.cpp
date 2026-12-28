// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include <algorithm>

#include "mp3_tag_size.h"
#include "re/mp3.h"

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "dr_mp3.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace re {
namespace {

// The decoder looks for a frame in what it gets, dr_mp3 wants several frames in a row to believe the first one.
constexpr size_t kWindow = 64 * 1024;
// Give up after this much without a frame: a large file that is no MP3 must not hold up the caller.
constexpr size_t kLongestGap = 1024 * 1024;

}  // namespace

struct Mp3Decoder::State {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t at = 0;
    drmp3dec decoder{};
    drmp3d_sample_t pcm[DRMP3_MAX_SAMPLES_PER_FRAME]{};  // the decoded frame
    int channels = 0;
    size_t frames = 0, used = 0;  // of pcm
    uint32_t pcm_rate = 0;        // of pcm
    uint32_t rate = 0;            // of what pull gave

    // The next frame with sound into pcm. false: the end.
    bool decode() {
        size_t gap = 0;
        while (at < size && gap < kLongestGap) {
            drmp3dec_frame_info info = {};
            const int window = static_cast<int>(std::min(size - at, kWindow));
            const int samples = drmp3dec_decode_frame(&decoder, data + at, window, pcm, &info);
            if (info.frame_bytes <= 0) return false;
            at += static_cast<size_t>(info.frame_bytes);
            gap += static_cast<size_t>(info.frame_bytes);
            if (samples <= 0 || info.channels < 1 || info.channels > 2 || info.sample_rate <= 0) continue;
            channels = info.channels;
            frames = static_cast<size_t>(samples);
            used = 0;
            pcm_rate = static_cast<uint32_t>(info.sample_rate);
            return true;
        }
        return false;
    }
};

Mp3Decoder::Mp3Decoder(std::unique_ptr<State> state) : state_(std::move(state)) {}
Mp3Decoder::~Mp3Decoder() = default;

std::unique_ptr<Mp3Decoder> Mp3Decoder::open(const uint8_t* data, size_t size) {
    auto state = std::make_unique<State>();
    state->data = data;
    state->size = size;
    while (const size_t tag = detail::id3v2_size(data + state->at, size - state->at)) state->at += tag;
    drmp3dec_init(&state->decoder);
    if (!state->decode()) return nullptr;
    state->rate = state->pcm_rate;
    return std::unique_ptr<Mp3Decoder>(new Mp3Decoder(std::move(state)));
}

uint32_t Mp3Decoder::rate() const {
    return state_->rate;
}

size_t Mp3Decoder::pull(int16_t* out, size_t frames) {
    State& s = *state_;
    size_t done = 0;
    while (done < frames) {
        if (s.used == s.frames && !s.decode()) break;
        if (s.pcm_rate != s.rate) {
            if (done > 0) break;
            s.rate = s.pcm_rate;
        }
        const size_t count = std::min(frames - done, s.frames - s.used);
        const size_t step = static_cast<size_t>(s.channels);
        for (size_t i = 0; i < count; ++i) {
            const drmp3d_sample_t* const in = s.pcm + (s.used + i) * step;
            out[2 * (done + i)] = in[0];
            out[2 * (done + i) + 1] = in[step - 1];
        }
        s.used += count;
        done += count;
    }
    return done;
}

}  // namespace re
