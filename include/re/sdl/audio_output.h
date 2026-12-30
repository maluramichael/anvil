// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Sound output on SDL2: the device pulls 16-bit stereo frames from a render callback. Nothing in here knows a mixer or
// game data; the game's mixer lives behind the callback.
//
// Without a device (silent, or in background mode, see re/background.h) a thread calls the callback at the pace of the
// clock into a scratch buffer, so sounds still end and the game sees the same timing as with output.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <thread>

#include "re/audio_options.h"

namespace re::sdl {

class AudioOutput {
public:
    // Fills `frames` stereo frames (interleaved left, right; 2 * frames samples) at `stereo_frames`. Runs on the SDL
    // audio thread (or the silent thread), so it must be thread-safe against the game. Exceptions are caught and
    // produce silence.
    using RenderFn = std::function<void(int16_t* stereo_frames, size_t frames)>;

    // rate: sample rate in Hz (SDL is not allowed to convert, the callback delivers exactly this). Never throws for
    // missing hardware: the output then runs silently, has_output() tells.
    // silent: never open a device, whatever the environment says (tests, a "no sound" switch).
    AudioOutput(uint32_t rate, RenderFn render, const char* background_env = "ANVIL_BACKGROUND", bool silent = false);
    // The same with the options of all platforms. ahead_ms: the largest block without a device, SDL chooses the buffer
    // of a device itself. No default for the options, a call with two arguments would be ambiguous.
    AudioOutput(uint32_t rate, RenderFn render, const AudioOutputOptions& options);
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    // false: no output (silent), everything else keeps working.
    bool has_output() const { return output_; }

    // Roughly how far ahead of what is audible the rendered sound is (one device buffer), 0 without output.
    double latency_seconds() const;

    // For diagnostics: frames the device has pulled (not counting the silent thread).
    uint64_t frames_written() const { return frames_written_; }
    // Always 0: SDL does not tell when a device ran dry. Here for the same interface as re::win32::AudioOutput.
    uint32_t underruns() const { return 0; }

private:
    void silent_loop(int block_ms);
    static void sdl_callback(void* self, uint8_t* stream, int bytes);

    uint32_t rate_;
    RenderFn render_;
    uint32_t device_ = 0;         // SDL_AudioDeviceID, 0: no output
    uint32_t device_frames_ = 0;  // buffer size of the device in frames
    std::thread silent_thread_;   // without a device: renders on in the pace of the clock
    std::atomic<bool> stop_{false};
    std::atomic<bool> output_{false};
    std::atomic<uint64_t> frames_written_{0};
};

}  // namespace re::sdl
