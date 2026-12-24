// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/sdl/audio_output.h"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "re/background.h"
#include "re/log.h"

namespace re::sdl {
namespace {
constexpr int kDeviceFrames = 1024;  // about 23 ms at 44.1 kHz
}  // namespace

AudioOutput::AudioOutput(uint32_t rate, RenderFn render, const char* background_env, bool silent)
    : rate_(rate ? rate : 44100), render_(std::move(render)) {
    try {
        if (silent) throw std::runtime_error("silent");
        // Background mode: test runs stay silent, the callback keeps running as without output.
        if (re::background_mode(background_env ? background_env : "ANVIL_BACKGROUND"))
            throw std::runtime_error("background mode");
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) throw std::runtime_error(SDL_GetError());
        SDL_AudioSpec want = {}, have = {};
        want.freq = int(rate_);
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = kDeviceFrames;
        want.callback = &AudioOutput::sdl_callback;
        want.userdata = this;
        // No conversion by SDL: the callback delivers exactly this format (allowed_changes = 0).
        const SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        if (dev == 0) {
            const std::string why = SDL_GetError();
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            throw std::runtime_error(why);
        }
        device_ = dev;
        device_frames_ = have.samples;
        output_ = true;
        SDL_PauseAudioDevice(dev, 0);
        re::log_line("Audio: SDL %d Hz 16-bit stereo, buffer %u frames", have.freq, device_frames_);
    } catch (const std::exception& e) {
        re::log_line("Audio off (runs silently): %s", e.what());
    }
    if (!output_) silent_thread_ = std::thread([this] { silent_loop(); });
}

AudioOutput::~AudioOutput() {
    stop_ = true;
    if (silent_thread_.joinable()) silent_thread_.join();
    if (device_) {
        SDL_CloseAudioDevice(device_);  // waits until the callback is done
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    re::log_line("Audio: %.1f s delivered", double(frames_written_) / rate_);
}

double AudioOutput::latency_seconds() const {
    // One device buffer ahead (the callback renders what goes into the next buffer).
    return output_ ? double(device_frames_) / double(rate_) : 0.0;
}

void AudioOutput::sdl_callback(void* self, uint8_t* stream, int bytes) {
    auto* d = static_cast<AudioOutput*>(self);
    const size_t frames = size_t(bytes) / 4;
    try {
        d->render_(reinterpret_cast<int16_t*>(stream), frames);
        d->frames_written_ += frames;
    } catch (...) {
        std::memset(stream, 0, size_t(bytes));  // never hand an exception back to the driver
    }
}

void AudioOutput::silent_loop() {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    uint64_t done = 0;
    std::vector<int16_t> scratch;
    while (!stop_) {
        const uint64_t due = uint64_t(std::chrono::duration<double>(Clock::now() - start).count() * rate_);
        if (due > done) {
            // After a long stall (breakpoint, suspend) do not render minutes at once.
            const size_t frames = size_t(std::min<uint64_t>(due - done, rate_));
            scratch.assign(frames * 2, 0);
            try {
                render_(scratch.data(), frames);
            } catch (...) {  // NOLINT(bugprone-empty-catch): silence is better than the end of the game
            }
            done = due;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

}  // namespace re::sdl
