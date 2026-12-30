// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Sound output on DirectSound. Only win32_audio_device opens a device, and it plays silence. Without a sound card (CI)
// it checks nothing.
#include <windows.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>

#include "audio_output_cases.h"
#include "re/audio_output.h"
#include "re/test.h"

using re::test::check;
using re::win32::AudioOutput;
using Clock = std::chrono::steady_clock;

static_assert(std::is_same_v<re::AudioOutput, re::win32::AudioOutput>);

namespace {

// Background mode for the length of one test.
class Background {
public:
    Background() { _putenv_s("ANVIL_BACKGROUND", "1"); }
    ~Background() { _putenv_s("ANVIL_BACKGROUND", ""); }
    Background(const Background&) = delete;
    Background& operator=(const Background&) = delete;
};

re::AudioOutputOptions always_silent() {
    re::AudioOutputOptions options;
    options.silence = re::Silence::Always;
    return options;
}

void sleep_ms(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

double seconds_since(Clock::time_point begin) {
    return std::chrono::duration<double>(Clock::now() - begin).count();
}

}  // namespace

RE_TEST(win32_audio_silent) {
    // Background mode: no device, the thread renders at the pace of the clock into a scratch buffer.
    const Background background;
    std::atomic<uint64_t> frames{0};
    std::atomic<int> calls{0};
    {
        const AudioOutput out(0, [&](int16_t* samples, size_t n) {
            frames += n;
            ++calls;
            for (size_t i = 0; i < n * 2; ++i) samples[i] = 1;  // the scratch buffer is writable for n frames
        });
        check(!out.has_output(), "background mode: no output");
        check(out.latency_seconds() == 0.0, "no output: no latency");
        sleep_ms(100);
        const uint64_t n = frames;
        check(n > 1000 && n < 44100 / 2, "100 ms of silence: several frames rendered (" + std::to_string(n) + ")");
        check(calls > 1, "the callback runs repeatedly");
    }
    const uint64_t after = frames;
    sleep_ms(50);
    check(frames == after, "destructor stops the thread");
}

RE_TEST(win32_audio_silent_parameter) {
    // Silence::Always: no device although background mode is off.
    std::atomic<uint64_t> frames{0};
    const AudioOutput out(44100, [&](int16_t*, size_t n) { frames += n; }, always_silent());
    check(!out.has_output() && out.latency_seconds() == 0.0, "silent: no output");
    for (int i = 0; i < 50 && frames == 0; ++i) sleep_ms(20);
    check(frames > 0 && out.frames_written() == 0, "silent: the callback runs, no device takes frames");
}

RE_TEST(win32_audio_exception) {
    // An exception in the callback never escapes: the thread survives and keeps asking.
    std::atomic<int> calls{0};
    {
        const AudioOutput out(
            44100,
            [&](int16_t*, size_t) {
                ++calls;
                throw 1;
            },
            always_silent());
        for (int i = 0; i < 100 && calls < 2; ++i) sleep_ms(20);
    }
    check(calls > 1, "throwing callback is called again (" + std::to_string(calls) + ")");
}

RE_TEST(win32_audio_paced_pull) {
    re::audio_cases::check_paced_pull<AudioOutput>();
}

RE_TEST(win32_audio_silent_second) {
    std::atomic<uint64_t> frames{0};
    const auto begin = Clock::now();
    const AudioOutput out(48000, [&](int16_t*, size_t n) { frames += n; }, always_silent());
    sleep_ms(1000);
    const double pulled = double(frames) / 48000;
    const double seconds = seconds_since(begin);
    check(std::abs(pulled - seconds) < 0.1 * seconds,
          std::to_string(pulled) + " s of frames in " + std::to_string(seconds) + " s");
}

RE_TEST(win32_audio_quick_end) {
    auto out = std::make_unique<AudioOutput>(44100, [](int16_t*, size_t) {}, always_silent());
    sleep_ms(30);
    const auto begin = Clock::now();
    out.reset();
    const double seconds = seconds_since(begin);
    check(seconds < 0.1, "the destructor returns at once: " + std::to_string(seconds) + " s");
}

RE_TEST(win32_audio_device) {
    // Silence::Never opens the device in background mode too. The callback plays silence.
    const Background background;
    re::AudioOutputOptions options;
    options.silence = re::Silence::Never;
    std::atomic<uint64_t> frames{0};
    std::atomic<bool> stall{false};
    const AudioOutput out(
        44100,
        [&](int16_t*, size_t n) {
            frames += n;
            if (stall.exchange(false)) sleep_ms(700);
        },
        options);
    if (!out.has_output()) {
        std::printf("  no sound card, nothing checked\n");
        return;
    }
    for (int i = 0; i < 100 && out.frames_written() == 0; ++i) sleep_ms(20);
    const uint64_t first = out.frames_written();
    const auto begin = Clock::now();
    sleep_ms(1000);
    const double pulled = double(out.frames_written() - first) / 44100;
    const double seconds = seconds_since(begin);
    check(first > 0 && std::abs(pulled - seconds) < 0.2,
          "the device takes its rate: " + std::to_string(pulled) + " s in " + std::to_string(seconds) + " s");
    check(out.latency_seconds() >= 0.1 && out.latency_seconds() < 0.5,
          "latency: " + std::to_string(out.latency_seconds()));
    const uint32_t before = out.underruns();
    stall = true;  // longer than the whole ring
    sleep_ms(1000);
    const uint64_t resumed = out.frames_written();
    sleep_ms(200);
    check(out.underruns() > before, "a stall counts as an underrun");
    check(out.has_output() && out.frames_written() > resumed, "and the output goes on after it");
    check(frames >= out.frames_written(), "every written frame came from the callback");
}
