// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Sound that another thread hands over piece by piece, for example that of a film: the decoder pushes, the mixer reads
// (Mixer::play) and reports how far it has played, which is what a film sets its picture to. While the feed is empty
// but open the voice is silent and waits; after close() it ends with the last frame. Thread safe. Link anvil::audio.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "re/lock.h"
#include "re/mixer.h"

namespace re {

class PcmFeed : public PcmSource {
public:
    PcmFeed(uint32_t rate, uint16_t channels);  // throws std::runtime_error for rate 0 or other than 1 or 2 channels

    // Appends frames, 16 bit, interleaved. Ignored after close(). Push before play(), then it does not begin with a
    // gap.
    void push(const int16_t* samples, size_t frames);
    // No more data: the voice ends when everything is played.
    void close();
    bool closed() const;

    uint64_t frames_pushed() const;
    // What the mixer has mixed into its output so far, never what it only read ahead.
    uint64_t frames_played() const;
    // Frames the mixer has not fetched yet.
    size_t queued() const;
    // Number of render() calls in which the feed was empty but not closed.
    uint32_t underruns() const;
    // Closed and played to the end.
    bool drained() const;

    uint32_t rate() const override { return rate_; }
    uint16_t channels() const override { return channels_; }
    size_t read(int16_t* out, size_t frames) override;
    bool ended() const override;
    bool rewind() override { return false; }
    void played(uint64_t frames_total) override;
    void starved() override;

private:
    size_t waiting() const { return (data_.size() - read_) / channels_; }  // under the lock

    const uint32_t rate_;
    const uint16_t channels_;
    mutable Lock lock_;
    std::vector<int16_t> data_;  // from read_ on not fetched yet
    size_t read_ = 0;            // in values, not frames
    uint64_t pushed_ = 0, played_ = 0;
    uint32_t underruns_ = 0;
    bool closed_ = false;
};

}  // namespace re
