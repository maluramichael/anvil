// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Software mixer, see re/mixer.h. Compiled without fused multiply-add (CMakeLists.txt): it rounds differently, and the
// samples should be the same on every build.
#include "re/mixer.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <string>
#include <utility>

#include "re/log.h"

namespace re {
namespace {

constexpr uint64_t kFrame = uint64_t(1) << 32;
constexpr uint64_t kMaxVariableStep = 4096 * kFrame;

double valid_speed(double speed) {
    return speed > 0.0 && std::isfinite(speed) ? speed : 1.0;
}

uint64_t convert_step_remainder(uint64_t rest, uint32_t from_rate, uint32_t to_rate) {
    if (rest <= UINT64_MAX / to_rate) return rest * to_rate / from_rate;
    // Extreme rates can overflow the product. Bound the number of frames a streaming decoder has to skip.
    return uint64_t((std::min)(double(kMaxVariableStep), double(rest) * to_rate / from_rate));
}

// Returns false for a non-looping clip that would start at or beyond its end.
bool clip_start(const SoundClip& clip, const SoundParams& params, uint64_t& pos) {
    const double offset = params.start_seconds;
    if (!(offset > 0.0) || !std::isfinite(offset)) return true;
    const double end = double(clip.frames());
    const double seconds = clip.seconds();
    double start = offset * clip.rate;
    if (params.loop) {
        if (offset == seconds) return true;
        if (!std::isfinite(start)) start = std::fmod(offset, seconds) * clip.rate;
        start = std::fmod(start, end);
    } else if (offset >= seconds || start >= end) {
        return false;
    }
    pos = uint64_t(start * kFrame);
    return true;
}

bool has_bit(uint32_t mask, int bit) {
    return ((mask >> bit) & 1u) != 0;
}

float limit_pan(float pan) {
    return (std::max)(-1.0f, (std::min)(1.0f, pan));
}

}  // namespace

WaveStream::WaveStream(std::shared_ptr<const MappedFile> file)
    : file_(std::move(file)), decoder_(WaveInfo::parse(file_->view())) {}

WaveStream::WaveStream(std::vector<uint8_t> bytes)
    : bytes_(std::move(bytes)), decoder_(WaveInfo::parse({bytes_.data(), bytes_.size()})) {}

// The buffer holds the frames from base_ on that were read and are not passed yet. It works without the length of the
// source: more is read only when the read position or its neighbour for the interpolation is missing.
class Mixer::Stream {
public:
    explicit Stream(std::shared_ptr<PcmSource> source)
        : source_(std::move(source)), channels_(source_->channels()), buffer_(kRoom * channels_) {}

    std::unique_ptr<Stream> next;  // follows when this one has ended

    uint32_t rate() const { return source_->rate(); }
    uint16_t channels() const { return channels_; }
    size_t count() const { return count_; }
    const int16_t* frame(size_t i) const { return &buffer_[i * channels_]; }

    // Makes sure that the buffer holds the frame at pos (fixed point 32.32) and the one after it, if there is one. pos
    // moves with the frames that leave the buffer in front.
    Supply fill(uint64_t& pos, bool loop) {
        for (;;) {
            const size_t at = size_t(pos >> 32);
            if (at < count_ && count_ - at > 1) return Supply::Ready;
            drop((std::min)(at, count_), pos);
            if (!source_->ended()) {
                const size_t got = source_->read(&buffer_[count_ * channels_], kRoom - count_);
                count_ += got;
                if (got > 0) continue;
                if (!source_->ended()) return Supply::Starved;
            }
            // A round without a single frame would never end.
            const bool empty_round = base_ + count_ == round_;
            if (!loop || empty_round || !source_->rewind()) return over(pos) ? Supply::Ended : Supply::Ready;
            last_round_ = round_;
            round_ = base_ + count_;
        }
    }

    // Everything is played and nothing will come. Asks the source, but reads nothing.
    bool finished(uint64_t pos) const { return over(pos) && source_->ended(); }

    void report(uint64_t pos) { source_->played(passed(pos)); }
    void report_starved() { source_->starved(); }

    // In frames from the start of the round that is heard. A new round begins at most one frame after pos (the
    // neighbour for the interpolation), so the start of the round before is enough.
    uint64_t position(uint64_t pos) const {
        const uint64_t at = passed(pos);
        return at - (at >= round_ ? round_ : last_round_);
    }

    double position_frames(uint64_t pos) const {
        const double fraction = over(pos) ? 0.0 : double(uint32_t(pos)) / double(kFrame);
        return double(position(pos)) + fraction;
    }

private:
    static constexpr size_t kRoom = 4096;  // frames, 93 ms at 44100 Hz

    bool over(uint64_t pos) const { return size_t(pos >> 32) >= count_; }
    // Frames of all rounds before pos. A large step may put pos behind the last frame.
    uint64_t passed(uint64_t pos) const { return base_ + (std::min)(size_t(pos >> 32), count_); }

    void drop(size_t frames, uint64_t& pos) {
        std::copy(buffer_.begin() + std::ptrdiff_t(frames * channels_),
                  buffer_.begin() + std::ptrdiff_t(count_ * channels_), buffer_.begin());
        count_ -= frames;
        base_ += frames;
        pos -= uint64_t(frames) << 32;
    }

    std::shared_ptr<PcmSource> source_;
    uint16_t channels_;
    std::vector<int16_t> buffer_;
    size_t count_ = 0;         // frames in the buffer
    uint64_t base_ = 0;        // frames of all rounds before the buffer
    uint64_t round_ = 0;       // where the newest round begins, counted like base_
    uint64_t last_round_ = 0;  // where the one before it began
};

Mixer::Mixer(const MixerConfig& config) : config_(config) {
    if (config_.rate == 0) config_.rate = 44100;
    config_.categories = (std::max)(1, (std::min)(32, config_.categories));
    category_volume_.assign(size_t(config_.categories), 1.0f);
}

Mixer::~Mixer() = default;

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

uint64_t Mixer::step_of(uint32_t rate, double speed) const {
    if (speed == 1.0) return (uint64_t(rate) << 32) / config_.rate;
    const double step = double(rate) / config_.rate * speed * double(kFrame);
    return uint64_t((std::max)(1.0, (std::min)(step, double(kMaxVariableStep))));
}

SoundHandle Mixer::play(std::shared_ptr<const SoundClip> clip, const SoundParams& params) {
    if (!clip || clip->frames() == 0 || clip->rate == 0 || clip->channels > 2 || !has_category(params.category))
        return 0;
    Voice v;
    if (clip->frames() > UINT32_MAX || !clip_start(*clip, params, v.pos)) return 0;
    v.speed = valid_speed(params.speed);
    v.step = step_of(clip->rate, v.speed);
    Streams gone;
    const LockGuard guard(lock_);
    if (once_per_frame_ && !params.loop && has_bit(config_.once_per_frame, params.category)) {
        if (std::find(started_.begin(), started_.end(), clip.get()) != started_.end()) return 0;
        started_.push_back(clip.get());
    }
    v.clip = std::move(clip);
    return add(std::move(v), params, gone);
}

SoundHandle Mixer::play(std::shared_ptr<PcmSource> source, const SoundParams& params) {
    return play(std::move(source), nullptr, params);
}

SoundHandle Mixer::play(std::shared_ptr<PcmSource> intro, std::shared_ptr<PcmSource> then, const SoundParams& params) {
    const auto usable = [](const PcmSource& s) { return s.rate() != 0 && s.channels() >= 1 && s.channels() <= 2; };
    if (!intro || !usable(*intro) || intro->ended() || !has_category(params.category)) return 0;
    if (then && !usable(*then)) return 0;
    Voice v;
    v.speed = valid_speed(params.speed);
    v.step = step_of(intro->rate(), v.speed);
    v.stream = std::make_unique<Stream>(std::move(intro));
    if (then && !then->ended()) v.stream->next = std::make_unique<Stream>(std::move(then));
    Streams gone;
    const LockGuard guard(lock_);
    return add(std::move(v), params, gone);
}

SoundHandle Mixer::add(Voice v, const SoundParams& params, Streams& gone) {
    if (voices_.size() >= config_.max_voices) {
        auto it = std::find_if(voices_.begin(), voices_.end(),
                               [this](const Voice& o) { return !o.loop && has_bit(config_.evictable, o.category); });
        if (it == voices_.end()) {
            take_stream(v, gone);
            return 0;
        }
        take_stream(*it, gone);
        voices_.erase(it);
    }
    v.handle = next_handle_++;
    if (next_handle_ == 0) next_handle_ = 1;
    v.category = params.category;
    v.volume = params.volume;
    v.pan = limit_pan(params.pan);
    v.loop = params.loop;
    v.send = params.send;
    voices_.push_back(std::move(v));
    return voices_.back().handle;
}

void Mixer::take_stream(Voice& v, Streams& gone) {
    if (v.stream) gone.push_back(std::move(v.stream));
}

template <class Match>
void Mixer::remove_voices(Match match, Streams& gone) {
    for (Voice& v : voices_)
        if (match(v)) take_stream(v, gone);
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(), match), voices_.end());
}

void Mixer::stop(SoundHandle h) {
    Streams gone;
    const LockGuard guard(lock_);
    remove_voices([h](const Voice& v) { return v.handle == h; }, gone);
}

void Mixer::stop_all() {
    Streams gone;
    const LockGuard guard(lock_);
    remove_voices([](const Voice&) { return true; }, gone);
}

void Mixer::stop_category(int category) {
    Streams gone;
    const LockGuard guard(lock_);
    remove_voices([category](const Voice& v) { return v.category == category; }, gone);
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

void Mixer::set_speed(SoundHandle h, double factor) {
    const LockGuard guard(lock_);
    if (Voice* v = find(h)) {
        v->speed = valid_speed(factor);
        v->step = step_of(v->stream ? v->stream->rate() : v->clip->rate, v->speed);
    }
}

void Mixer::set_paused(SoundHandle h, bool paused) {
    const LockGuard guard(lock_);
    if (Voice* v = find(h)) v->paused = paused;
}

int Mixer::position_ms(SoundHandle h) const {
    const LockGuard guard(lock_);
    const Voice* v = h ? find(h) : nullptr;
    if (!v) return -1;
    if (v->stream) return int(v->stream->position(v->pos) * 1000 / v->stream->rate());
    return int((v->pos >> 32) * 1000 / v->clip->rate);
}

double Mixer::position_frames(SoundHandle h) const {
    const LockGuard guard(lock_);
    const Voice* v = find(h);
    if (!v) return -1.0;
    if (v->stream) return v->stream->position_frames(v->pos);
    const uint64_t end = uint64_t(v->clip->frames()) << 32;
    // NOLINTNEXTLINE(clang-analyzer-core.DivideZero): play() refuses empty clips, end is never 0.
    const uint64_t pos = v->loop ? v->pos % end : v->pos;
    return double(pos) / double(kFrame);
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

void Mixer::set_mix_hook(MixHook hook) {
    const LockGuard guard(lock_);
    mix_hook_.swap(hook);  // Release the previous callback after unlocking.
}

Mixer::Gains Mixer::gains_of(const Voice& v) const {
    const float cat = category_volume_[size_t(v.category)];
    // Linear balance: the middle plays both sides fully, all the way left only the left one.
    Gains gain = v.direct ? Gains{v.left * cat, v.right * cat}
                          : Gains{v.volume * cat * (std::min)(1.0f, 1.0f - v.pan),
                                  v.volume * cat * (std::min)(1.0f, 1.0f + v.pan)};
    if (v.send && mix_hook_) gain.send = (std::max)(gain.left, gain.right);
    return gain;
}

void Mixer::mix_frame(size_t i, float left, float right, const Gains& gain) {
    mix_[i * 2] += left * gain.left;
    mix_[i * 2 + 1] += right * gain.right;
    if (gain.send != 0.0f) send_[i] += (left + right) * 0.5f * gain.send;
}

bool Mixer::mix_voice(Voice& v, size_t frames) {
    const SoundClip& c = *v.clip;
    const size_t n = c.frames();
    const uint64_t end = uint64_t(n) << 32;
    const size_t ch = c.channels;
    const Gains gain = gains_of(v);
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
        mix_frame(i, l, r, gain);
        if (v.step > UINT64_MAX - v.pos) {
            if (!v.loop) return false;
            // NOLINTNEXTLINE(clang-analyzer-core.DivideZero): play() refuses empty clips, end is never 0.
            v.pos = (v.step - (end - v.pos)) % end;
            continue;
        }
        v.pos += v.step;
    }
    return v.pos < end || v.loop;
}

Mixer::Supply Mixer::fill_stream(Voice& v, Streams& gone) {
    const Supply supply = v.stream->fill(v.pos, v.loop && !v.stream->next);
    if (supply != Supply::Ended || !v.stream->next) return supply;

    // Without a gap: the part of the step that reaches beyond the end counts at the rate of the next stream.
    const uint64_t rest = v.pos - (uint64_t(v.stream->count()) << 32);
    v.stream->report(v.pos);
    std::unique_ptr<Stream> next = std::move(v.stream->next);
    v.pos = convert_step_remainder(rest, v.stream->rate(), next->rate());
    v.step = step_of(next->rate(), v.speed);
    take_stream(v, gone);
    v.stream = std::move(next);
    return v.stream->fill(v.pos, v.loop);
}

bool Mixer::mix_stream(Voice& v, size_t frames, Streams& gone) {
    const Gains gain = gains_of(v);
    const float scale = 1.0f / 4294967296.0f;
    for (size_t i = 0; i < frames; ++i) {
        const Supply supply = fill_stream(v, gone);
        if (supply == Supply::Starved) v.stream->report_starved();
        if (supply != Supply::Ready) {
            v.stream->report(v.pos);
            return supply == Supply::Starved;
        }
        const Stream& s = *v.stream;
        const size_t a = size_t(v.pos >> 32);
        const float t = float(uint32_t(v.pos)) * scale;
        const int16_t* pa = s.frame(a);
        const int16_t* pb = a + 1 < s.count() ? s.frame(a + 1) : pa;
        const float l = pa[0] + (pb[0] - pa[0]) * t;
        const float r = s.channels() == 2 ? pa[1] + (pb[1] - pa[1]) * t : l;
        mix_frame(i, l, r, gain);
        v.pos += v.step;
    }
    bool on = !v.stream->finished(v.pos);
    // Resolve a known boundary even when the last step lands there. The position is then in the next round or part.
    if (!on && (v.loop || v.stream->next)) on = frames == 0 || fill_stream(v, gone) != Supply::Ended;
    v.stream->report(v.pos);
    return on;
}

void Mixer::render(int16_t* stereo_out, size_t frames) {
    Streams gone;
    std::vector<std::string> errors;
    render_locked(stereo_out, frames, gone, errors);
    for (const std::string& e : errors) log_line("mixer: a stream broke off: %s", e.c_str());
}

void Mixer::render_locked(int16_t* stereo_out, size_t frames, Streams& gone, std::vector<std::string>& errors) {
    const LockGuard guard(lock_);
    mix_.assign(frames * 2, 0.0f);
    if (mix_hook_) send_.assign(frames, 0.0f);
    for (size_t i = 0; i < voices_.size();) {
        Voice& v = voices_[i];
        bool on = true;
        if (!v.paused && (!hold_ || !has_bit(config_.held, v.category))) {
            try {
                on = v.stream ? mix_stream(v, frames, gone) : mix_voice(v, frames);
            } catch (const std::exception& e) {
                on = false;
                errors.emplace_back(e.what());
            }
        }
        if (on) {
            ++i;
        } else {
            take_stream(v, gone);
            voices_.erase(voices_.begin() + std::ptrdiff_t(i));
        }
    }
    if (mix_hook_) mix_hook_(mix_.data(), send_.data(), frames);
    write_output(stereo_out);
}

void Mixer::write_output(int16_t* stereo_out) {
    for (size_t i = 0; i < mix_.size(); ++i) {
        const float s = std::floor(mix_[i] * master_ + 0.5f);
        int16_t o = 0;
        if (s > 32767.0f) {
            o = 32767;
            ++clipped_;
        } else if (s < -32768.0f) {
            o = -32768;
            ++clipped_;
        } else if (!std::isnan(s)) {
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
