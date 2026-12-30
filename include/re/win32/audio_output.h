// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Sound output on DirectSound 8 (Windows XP and up), the twin of re/sdl/audio_output.h: a thread pulls 16-bit stereo
// frames from a render callback. Nothing in here knows a mixer or game data. It needs no window and plays on while the
// game is not in front.
//
// Without a device (silent by the options, no sound card, or the device failed) the thread calls the callback at the
// pace of the clock and drops the samples, so sounds still end and films keep their time.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include "re/audio_options.h"

namespace re::win32 {

class AudioOutput {
public:
    // Fills `frames` stereo frames (interleaved left, right; 2 * frames samples) at `stereo_frames`, which hold silence
    // before. Runs on the thread of the output, so it must be thread-safe against the game. Every frame is asked for
    // once, in order. Exceptions are caught and produce silence.
    using RenderFn = std::function<void(int16_t* stereo_frames, size_t frames)>;

    // rate: sample rate in Hz, 0 means 44100. Never throws for missing hardware: has_output() tells.
    AudioOutput(uint32_t rate, RenderFn render, const AudioOutputOptions& options = {});
    ~AudioOutput();  // returns when no callback runs and none will start
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    // false: no output (silent), everything else keeps working.
    bool has_output() const;

    // Roughly how far ahead of what is audible the rendered sound is, 0 without output.
    double latency_seconds() const;

    // For diagnostics: frames handed to the device (not those rendered without one), and how often it ran dry.
    uint64_t frames_written() const;
    uint32_t underruns() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace re::win32
