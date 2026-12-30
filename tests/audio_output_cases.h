// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The case that the sound output of every platform passes. A test file calls it from an RE_TEST.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "re/audio_options.h"
#include "re/test.h"

namespace re::audio_cases {

// Silence::Always: the callback is asked for the frames of the time that has passed, each once, in small blocks.
template <class Output>
void check_paced_pull() {
    using Clock = std::chrono::steady_clock;
    constexpr uint32_t kRate = 22050;
    re::AudioOutputOptions options;
    options.silence = re::Silence::Always;
    options.ahead_ms = 20;
    std::mutex mutex;
    uint64_t frames = 0;
    size_t largest = 0;
    bool stall = true;
    const auto begin = Clock::now();
    {
        Output out(
            kRate,
            [&](int16_t*, size_t n) {
                bool wait = false;
                {
                    const std::lock_guard<std::mutex> lock(mutex);
                    frames += n;
                    largest = std::max(largest, n);
                    wait = std::exchange(stall, false);
                }
                // What is due after this comes in several blocks.
                if (wait) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            },
            options);
        re::test::check(!out.has_output() && out.latency_seconds() == 0.0, "silent: no output, no latency");
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        re::test::check(out.frames_written() == 0 && out.underruns() == 0, "silent: nothing goes to a device");
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - begin).count();
    const double pulled = double(frames) / kRate;
    re::test::check(pulled > seconds - 0.1 && pulled < seconds + 0.1,
                    "asked for " + std::to_string(pulled) + " s of frames in " + std::to_string(seconds) + " s");
    re::test::check(largest <= kRate * 20 / 1000, "no block above ahead_ms: " + std::to_string(largest));
}

}  // namespace re::audio_cases
