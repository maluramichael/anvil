// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/win32/audio_output.h"

#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <process.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../src/audio_pull.h"
#include "re/com_ptr.h"
#include "re/log.h"

namespace re::win32 {
namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kFrameBytes = 4;  // 16 bit stereo
constexpr uint32_t kRingMs = 500;
constexpr DWORD kServiceMs = 10;
constexpr uint32_t kMarginMs = 2 * kServiceMs;  // kept in front of the write cursor, and tolerance of the play cursor
constexpr auto kDeadAfter = std::chrono::seconds(1);

void check(HRESULT hr, const char* what) {
    if (SUCCEEDED(hr)) return;
    char text[128];
    std::snprintf(text, sizeof(text), "DirectSound: %s failed (HRESULT 0x%08lX)", what, static_cast<unsigned long>(hr));
    throw std::runtime_error(text);
}

class Event {
public:
    Event() : handle_(CreateEventA(nullptr, TRUE, FALSE, nullptr)) {
        if (!handle_) throw std::runtime_error("Audio: CreateEvent failed");
    }
    ~Event() { CloseHandle(handle_); }
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;

    void set() { SetEvent(handle_); }
    bool wait(DWORD ms) const { return WaitForSingleObject(handle_, ms) != WAIT_TIMEOUT; }

private:
    HANDLE handle_;
};

}  // namespace

// The constructor opens the device, after that only the thread touches it until the destructor has joined the thread.
// What the game reads meanwhile is atomic, so there is no lock.
class AudioOutput::Impl {
public:
    Impl(uint32_t rate, RenderFn render, const AudioOutputOptions& options);
    ~Impl();
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    std::atomic<bool> output{false};
    std::atomic<uint32_t> latency_bytes{0};
    std::atomic<uint64_t> frames_written{0};
    std::atomic<uint32_t> underruns{0};
    const uint32_t rate;

private:
    static unsigned __stdcall thread_main(void* self);
    void run();
    void open_device();
    void play_from_silence();
    void service();
    void service_silent();
    bool restored();
    bool fill(uint32_t bytes);
    uint32_t bytes_of(uint32_t ms) const { return uint32_t(uint64_t(rate) * ms / 1000) * kFrameBytes; }

    RenderFn render_;
    uint32_t ahead_ms_;
    uint32_t ring_bytes_;
    audio_pull::PacedPull paced_;
    std::vector<int16_t> block_;

    // Released in reverse order: the buffers before the device.
    ComPtr<IDirectSound8> device_;
    ComPtr<IDirectSoundBuffer> primary_;
    ComPtr<IDirectSoundBuffer> buffer_;
    uint32_t write_pos_ = 0;  // in the ring, where the next frame goes
    uint32_t queued_ = 0;     // bytes between the play cursor and write_pos_ after the last service
    bool in_step_ = false;    // false: write_pos_ is not yet set to the write cursor (start, restored buffer)
    Clock::time_point serviced_;
    Clock::time_point filled_;

    Event stop_;
    HANDLE thread_ = nullptr;
};

AudioOutput::Impl::Impl(uint32_t rate_hz, RenderFn render, const AudioOutputOptions& options)
    : rate(rate_hz ? rate_hz : 44100),
      render_(std::move(render)),
      ahead_ms_(uint32_t(std::clamp(options.ahead_ms, 10, 400))),
      ring_bytes_(bytes_of(kRingMs)),
      paced_(rate, options.ahead_ms) {
    const char* silent = audio_pull::silence_reason(options);
    try {
        if (silent) throw std::runtime_error(silent);
        open_device();
        latency_bytes = bytes_of(ahead_ms_);
        output = true;
        re::log_line("Audio: DirectSound %u Hz 16-bit stereo, %u ms ahead", rate, ahead_ms_);
    } catch (const std::exception& e) {
        buffer_.reset();
        primary_.reset();
        device_.reset();
        re::log_line("Audio off (runs silently): %s", e.what());
    }
    paced_.restart();
    // Not std::thread: its start uses the mutex of the runtime, see re/lock.h.
    thread_ = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, &Impl::thread_main, this, 0, nullptr));
    if (!thread_) throw std::runtime_error("Audio: the thread does not start");
    SetThreadPriority(thread_, THREAD_PRIORITY_ABOVE_NORMAL);  // must not starve while the game draws
}

AudioOutput::Impl::~Impl() {
    stop_.set();
    WaitForSingleObject(thread_, INFINITE);
    CloseHandle(thread_);
    if (buffer_) buffer_->Stop();
    re::log_line("Audio: %.1f s delivered, %u underruns", double(frames_written) / rate, unsigned(underruns));
}

void AudioOutput::Impl::open_device() {
    check(DirectSoundCreate8(nullptr, device_.put(), nullptr), "DirectSoundCreate8");
    // PRIORITY allows to set the format of the primary buffer, which is 22 kHz 8 bit otherwise.
    check(device_->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY), "SetCooperativeLevel");

    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = rate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = kFrameBytes;
    format.nAvgBytesPerSec = rate * kFrameBytes;

    DSBUFFERDESC primary = {};
    primary.dwSize = sizeof(primary);
    primary.dwFlags = DSBCAPS_PRIMARYBUFFER;
    if (FAILED(device_->CreateSoundBuffer(&primary, primary_.put(), nullptr)) || FAILED(primary_->SetFormat(&format)))
        re::log_line("Audio: the primary buffer keeps its format");

    DSBUFFERDESC ring = {};
    ring.dwSize = sizeof(ring);
    ring.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_GLOBALFOCUS;
    ring.dwBufferBytes = ring_bytes_;
    ring.lpwfxFormat = &format;
    check(device_->CreateSoundBuffer(&ring, buffer_.put(), nullptr), "CreateSoundBuffer");
    play_from_silence();
}

void AudioOutput::Impl::play_from_silence() {
    void* data = nullptr;
    DWORD bytes = 0;
    check(buffer_->Lock(0, 0, &data, &bytes, nullptr, nullptr, DSBLOCK_ENTIREBUFFER), "Lock");
    std::memset(data, 0, bytes);
    check(buffer_->Unlock(data, bytes, nullptr, 0), "Unlock");
    check(buffer_->Play(0, 0, DSBPLAY_LOOPING), "Play");
    in_step_ = false;
    serviced_ = filled_ = Clock::now();
}

unsigned __stdcall AudioOutput::Impl::thread_main(void* self) {
    static_cast<Impl*>(self)->run();
    return 0;
}

void AudioOutput::Impl::run() {
    while (!stop_.wait(kServiceMs)) {
        if (!output) {
            service_silent();
            continue;
        }
        try {
            service();
        } catch (const std::exception& e) {
            re::log_line("Audio off (runs on silently): %s", e.what());
            output = false;
            buffer_->Stop();
        }
    }
}

void AudioOutput::Impl::service_silent() {
    paced_.pull_due(render_, block_, [this] { return stop_.wait(0); });
}

// Another program can take the device on Windows XP; the buffer is lost until that program gives it back.
bool AudioOutput::Impl::restored() {
    const HRESULT hr = buffer_->Restore();
    if (hr == DSERR_BUFFERLOST) return false;
    check(hr, "Restore");
    play_from_silence();
    return true;
}

void AudioOutput::Impl::service() {
    DWORD status = 0;
    check(buffer_->GetStatus(&status), "GetStatus");
    if ((status & DSBSTATUS_BUFFERLOST) && !restored()) return service_silent();

    DWORD play = 0, write = 0;
    check(buffer_->GetCurrentPosition(&play, &write), "GetCurrentPosition");
    // Whole frames, whatever the driver says; otherwise left and right would swap.
    play -= play % kFrameBytes;
    write = (write + kFrameBytes - 1) / kFrameBytes * kFrameBytes % ring_bytes_;
    const auto now = Clock::now();
    const auto distance = [this](uint32_t from, uint32_t to) { return (to + ring_bytes_ - from) % ring_bytes_; };
    const uint32_t safe = distance(play, write);  // the device already takes these bytes
    uint32_t queued = distance(play, write_pos_);
    // The queue only gets shorter by itself. If it looks longer, the play cursor has passed write_pos_; after a stall
    // as long as the ring the positions say nothing any more.
    const bool dry = queued < safe || queued > queued_ + bytes_of(kMarginMs) ||
                     now - serviced_ >= std::chrono::milliseconds(kRingMs - kMarginMs);
    if (dry || !in_step_) {
        if (in_step_) ++underruns;
        write_pos_ = write;
        queued = safe;
        in_step_ = true;
    }
    serviced_ = now;
    queued_ = queued;

    const uint32_t target = std::min(std::max(bytes_of(ahead_ms_), safe + bytes_of(std::max(ahead_ms_ / 4, kMarginMs))),
                                     bytes_of(kRingMs - 2 * kMarginMs));
    if (queued < target) {
        if (!fill(target - queued)) return service_silent();
        queued_ = target;
        latency_bytes = target;
        filled_ = now;
    } else if (now - filled_ > kDeadAfter) {
        throw std::runtime_error("the device stands still");
    }
    paced_.restart();
}

// false: the buffer was lost just now, nothing is rendered.
bool AudioOutput::Impl::fill(uint32_t bytes) {
    void *first = nullptr, *second = nullptr;
    DWORD first_bytes = 0, second_bytes = 0;
    const HRESULT hr = buffer_->Lock(write_pos_, bytes, &first, &first_bytes, &second, &second_bytes, 0);
    if (hr == DSERR_BUFFERLOST) return false;
    check(hr, "Lock");
    // Rendered after the lock, so no frame is asked for that has no place.
    audio_pull::render_block(render_, block_, bytes / kFrameBytes);
    std::memcpy(first, block_.data(), first_bytes);
    if (second) std::memcpy(second, reinterpret_cast<const char*>(block_.data()) + first_bytes, second_bytes);
    check(buffer_->Unlock(first, first_bytes, second, second_bytes), "Unlock");
    write_pos_ = (write_pos_ + bytes) % ring_bytes_;
    frames_written += bytes / kFrameBytes;
    return true;
}

AudioOutput::AudioOutput(uint32_t rate, RenderFn render, const AudioOutputOptions& options)
    : impl_(std::make_unique<Impl>(rate, std::move(render), options)) {}

AudioOutput::~AudioOutput() = default;

bool AudioOutput::has_output() const {
    return impl_->output;
}

double AudioOutput::latency_seconds() const {
    return impl_->output ? double(impl_->latency_bytes) / kFrameBytes / impl_->rate : 0.0;
}

uint64_t AudioOutput::frames_written() const {
    return impl_->frames_written;
}

uint32_t AudioOutput::underruns() const {
    return impl_->underruns;
}

}  // namespace re::win32
