// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What the sound outputs of all systems share: the rule for silence, one guarded call of the render callback, and the
// pull at the pace of the clock without a device. Internal, not for games.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "re/audio_options.h"
#include "re/background.h"

namespace re::audio_pull {

using RenderFn = std::function<void(int16_t* stereo_frames, size_t frames)>;

// Why no device is opened, nullptr: open one.
inline const char* silence_reason(const AudioOutputOptions& options) {
    if (options.silence == Silence::Always) return "silent";
    const char* env = options.background_env ? options.background_env : "ANVIL_BACKGROUND";
    if (options.silence == Silence::InBackground && background_mode(env)) return "background mode";
    return nullptr;
}

// Renders `frames` frames into `block`. An exception in the callback gives silence for the whole block.
inline void render_block(const RenderFn& render, std::vector<int16_t>& block, size_t frames) {
    block.assign(frames * 2, 0);
    try {
        render(block.data(), frames);
    } catch (...) {
        block.assign(frames * 2, 0);
    }
}

// Asks for the frames that are due by the clock and drops them.
class PacedPull {
public:
    PacedPull(uint32_t rate, int block_ms)
        : rate_(rate), block_frames_(std::max<uint64_t>(uint64_t(std::max(block_ms, 1)) * rate / 1000, 1)) {}

    // The clock starts here.
    void restart() {
        start_ = Clock::now();
        done_ = 0;
    }

    // Everything due since the last call, in blocks of at most block_ms. stopped() is asked before each block.
    template <class Stopped>
    void pull_due(const RenderFn& render, std::vector<int16_t>& scratch, const Stopped& stopped) {
        const auto due = uint64_t(std::chrono::duration<double>(Clock::now() - start_).count() * rate_);
        if (due <= done_) return;
        // After a long stall (breakpoint, suspend) do not render minutes at once.
        uint64_t left = std::min<uint64_t>(due - done_, rate_);
        done_ = due;
        while (left > 0 && !stopped()) {
            const uint64_t frames = std::min(left, block_frames_);
            render_block(render, scratch, size_t(frames));
            left -= frames;
        }
    }

private:
    using Clock = std::chrono::steady_clock;

    uint32_t rate_;
    uint64_t block_frames_;
    Clock::time_point start_ = Clock::now();
    uint64_t done_ = 0;
};

}  // namespace re::audio_pull
