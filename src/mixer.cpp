// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Software mixer, see re/mixer.h. Compiled without fused multiply-add (CMakeLists.txt): it rounds differently, and the
// samples should be the same on every build.
#include "re/mixer.h"

#include <algorithm>
#include <cmath>

namespace re {
namespace {

bool has_bit(uint32_t mask, int bit) {
    return ((mask >> bit) & 1u) != 0;
}

float limit_pan(float pan) {
    return (std::max)(-1.0f, (std::min)(1.0f, pan));
}

}  // namespace

Mixer::Mixer(const MixerConfig& config) : config_(config) {
    if (config_.rate == 0) config_.rate = 44100;
    config_.categories = (std::max)(1, (std::min)(32, config_.categories));
    category_volume_.assign(size_t(config_.categories), 1.0f);
}

Mixer::Voice* Mixer::find(SoundHandle h) {
    for (Voice& v : voices_)
        if (v.handle == h) return &v;
    return nullptr;
}

const Mixer::Voice* Mixer::find(SoundHandle h) const {
    for (const Voice& v : voices_)
        if (v.handle == h) return &v;
    return nullptr;
}

SoundHandle Mixer::play(std::shared_ptr<const SoundClip> clip, const SoundParams& params) {
    if (!clip || clip->frames() == 0 || clip->rate == 0 || clip->channels > 2 || !has_category(params.category))
        return 0;
    const LockGuard guard(lock_);
    if (once_per_frame_ && !params.loop && has_bit(config_.once_per_frame, params.category)) {
        if (std::find(started_.begin(), started_.end(), clip.get()) != started_.end()) return 0;
        started_.push_back(clip.get());
    }
    if (voices_.size() >= config_.max_voices) {
        auto it = std::find_if(voices_.begin(), voices_.end(),
                               [this](const Voice& v) { return !v.loop && has_bit(config_.evictable, v.category); });
        if (it == voices_.end()) return 0;
        voices_.erase(it);
    }
    Voice v;
    v.handle = next_handle_++;
    if (next_handle_ == 0) next_handle_ = 1;
    v.category = params.category;
    v.step = (uint64_t(clip->rate) << 32) / config_.rate;
    v.clip = std::move(clip);
    v.volume = params.volume;
    v.pan = limit_pan(params.pan);
    v.loop = params.loop;
    voices_.push_back(std::move(v));
    return voices_.back().handle;
}

void Mixer::stop(SoundHandle h) {
    const LockGuard guard(lock_);
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [h](const Voice& v) { return v.handle == h; }),
                  voices_.end());
}

void Mixer::stop_all() {
    const LockGuard guard(lock_);
    voices_.clear();
}

void Mixer::stop_category(int category) {
    const LockGuard guard(lock_);
    voices_.erase(
        std::remove_if(voices_.begin(), voices_.end(), [category](const Voice& v) { return v.category == category; }),
        voices_.end());
}

bool Mixer::playing(SoundHandle h) const {
    const LockGuard guard(lock_);
    return h != 0 && find(h) != nullptr;
}

size_t Mixer::voice_count() const {
    const LockGuard guard(lock_);
    return voices_.size();
}

void Mixer::set_volume(SoundHandle h, float volume) {
    const LockGuard guard(lock_);
    if (Voice* v = find(h)) {
        v->volume = volume;
        v->direct = false;
    }
}

void Mixer::set_pan(SoundHandle h, float pan) {
    const LockGuard guard(lock_);
    if (Voice* v = find(h)) {
        v->pan = limit_pan(pan);
        v->direct = false;
    }
}

void Mixer::set_gains(SoundHandle h, float left, float right) {
    const LockGuard guard(lock_);
    if (Voice* v = find(h)) {
        v->left = left;
        v->right = right;
        v->direct = true;
    }
}

int Mixer::position_ms(SoundHandle h) const {
    const LockGuard guard(lock_);
    const Voice* v = h ? find(h) : nullptr;
    return v ? int((v->pos >> 32) * 1000 / v->clip->rate) : -1;
}

void Mixer::set_master_volume(float v) {
    const LockGuard guard(lock_);
    master_ = (std::max)(0.0f, v);
}

void Mixer::set_category_volume(int category, float v) {
    const LockGuard guard(lock_);
    if (has_category(category)) category_volume_[size_t(category)] = (std::max)(0.0f, v);
}

float Mixer::category_volume(int category) const {
    const LockGuard guard(lock_);
    return has_category(category) ? category_volume_[size_t(category)] : 0.0f;
}

void Mixer::set_hold(bool hold) {
    const LockGuard guard(lock_);
    hold_ = hold;
}

void Mixer::set_once_per_frame(bool once) {
    const LockGuard guard(lock_);
    once_per_frame_ = once;
}

void Mixer::next_frame() {
    const LockGuard guard(lock_);
    started_.clear();
}

bool Mixer::mix_voice(Voice& v, size_t frames) {
    const SoundClip& c = *v.clip;
    const size_t n = c.frames();
    const uint64_t end = uint64_t(n) << 32;
    const size_t ch = c.channels;
    const float cat = category_volume_[size_t(v.category)];
    // Linear balance: the middle plays both sides fully, all the way left only the left one.
    const float gl = v.direct ? v.left * cat : v.volume * cat * (std::min)(1.0f, 1.0f - v.pan);
    const float gr = v.direct ? v.right * cat : v.volume * cat * (std::min)(1.0f, 1.0f + v.pan);
    const float scale = 1.0f / 4294967296.0f;
    for (size_t i = 0; i < frames; ++i) {
        if (v.pos >= end) {
            if (!v.loop) return false;
            // NOLINTNEXTLINE(clang-analyzer-core.DivideZero): play() refuses empty clips, end is never 0.
            v.pos %= end;
        }
        const size_t a = size_t(v.pos >> 32);
        // Neighbour for the linear interpolation; at the end of a loop it is the start.
        const size_t b = a + 1 < n ? a + 1 : (v.loop ? 0 : a);
        const float t = float(uint32_t(v.pos)) * scale;
        const int16_t* pa = &c.samples[a * ch];
        const int16_t* pb = &c.samples[b * ch];
        const float l = pa[0] + (pb[0] - pa[0]) * t;
        const float r = ch == 2 ? pa[1] + (pb[1] - pa[1]) * t : l;
        mix_[i * 2] += l * gl;
        mix_[i * 2 + 1] += r * gr;
        v.pos += v.step;
    }
    return v.pos < end || v.loop;
}

void Mixer::render(int16_t* stereo_out, size_t frames) {
    const LockGuard guard(lock_);
    mix_.assign(frames * 2, 0.0f);
    for (size_t i = 0; i < voices_.size();) {
        if (hold_ && has_bit(config_.held, voices_[i].category)) {
            ++i;
        } else if (mix_voice(voices_[i], frames)) {
            ++i;
        } else {
            voices_.erase(voices_.begin() + std::ptrdiff_t(i));
        }
    }
    for (size_t i = 0; i < frames * 2; ++i) {
        const float s = std::floor(mix_[i] * master_ + 0.5f);
        int16_t o = 0;
        if (s > 32767.0f) {
            o = 32767;
            ++clipped_;
        } else if (s < -32768.0f) {
            o = -32768;
            ++clipped_;
        } else {
            o = int16_t(s);
        }
        stereo_out[i] = o;
        const int level = (std::min)(o < 0 ? -int(o) : int(o), 32767);
        int& peak = (i & 1) ? peak_right_ : peak_left_;
        peak = (std::max)(peak, level);
    }
}

uint64_t Mixer::clipped() const {
    const LockGuard guard(lock_);
    return clipped_;
}

void Mixer::take_peaks(int& left, int& right) {
    const LockGuard guard(lock_);
    left = peak_left_;
    right = peak_right_;
    peak_left_ = peak_right_ = 0;
}

}  // namespace re
