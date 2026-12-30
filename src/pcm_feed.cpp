// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Sound from another thread, see re/pcm_feed.h.
#include "re/pcm_feed.h"

#include <algorithm>
#include <stdexcept>

namespace re {

PcmFeed::PcmFeed(uint32_t rate, uint16_t channels) : rate_(rate), channels_(channels) {
    if (rate == 0 || channels < 1 || channels > 2) throw std::runtime_error("PcmFeed: rate 0 or not 1 or 2 channels");
}

void PcmFeed::push(const int16_t* samples, size_t frames) {
    const LockGuard guard(lock_);
    if (closed_) return;
    // Throw away what was fetched before the buffer grows.
    if (read_ > 0 && read_ >= data_.size() / 2) {
        data_.erase(data_.begin(), data_.begin() + std::ptrdiff_t(read_));
        read_ = 0;
    }
    data_.insert(data_.end(), samples, samples + frames * channels_);
    pushed_ += frames;
}

void PcmFeed::close() {
    const LockGuard guard(lock_);
    closed_ = true;
}

bool PcmFeed::closed() const {
    const LockGuard guard(lock_);
    return closed_;
}

uint64_t PcmFeed::frames_pushed() const {
    const LockGuard guard(lock_);
    return pushed_;
}

uint64_t PcmFeed::frames_played() const {
    const LockGuard guard(lock_);
    return played_;
}

size_t PcmFeed::queued() const {
    const LockGuard guard(lock_);
    return waiting();
}

uint32_t PcmFeed::underruns() const {
    const LockGuard guard(lock_);
    return underruns_;
}

bool PcmFeed::drained() const {
    const LockGuard guard(lock_);
    return closed_ && played_ >= pushed_;
}

size_t PcmFeed::read(int16_t* out, size_t frames) {
    const LockGuard guard(lock_);
    const size_t n = (std::min)(frames, waiting());
    const auto from = data_.begin() + std::ptrdiff_t(read_);
    std::copy(from, from + std::ptrdiff_t(n * channels_), out);
    read_ += n * channels_;
    return n;
}

bool PcmFeed::ended() const {
    const LockGuard guard(lock_);
    return closed_ && waiting() == 0;
}

void PcmFeed::played(uint64_t frames_total) {
    const LockGuard guard(lock_);
    played_ = frames_total;
}

void PcmFeed::starved() {
    const LockGuard guard(lock_);
    ++underruns_;
}

}  // namespace re
