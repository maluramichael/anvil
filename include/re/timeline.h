// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
//
// The one source of time: the logic counts ticks, picture and sound derive their time from it and
// never ask the clock themselves. Whoever keeps a position of its own (sound, film, animation) registers with on_jump;
// loading, skipping and scene changes all go through jump(). Model for the bug this prevents: an
// audio output that remembers its start point at the first frame and plays minutes late after skipping.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace re {

// Why it jumped. On a scene change the sound realigns (what the new scene has already started
// stays), only on loading it is discarded (re-stta: otherwise a dialogue started during creation would be lost).
enum class Jump { Scene, Load, Skip };

class Timeline {
public:
    using ListenerId = std::size_t;

    explicit Timeline(double hz, int max_catch_up = 4) : hz_(hz), max_catch_up_(max_catch_up) {}

    // How many logic steps are due after elapsed seconds of real time. If the loop hangs longer, not
    // everything is caught up. speed is the time lapse. Headless you do not need due(): just step() in a loop.
    int due(double elapsed, int speed = 1) {
        pending_ += elapsed * hz_;
        int n = static_cast<int>(std::floor(pending_ + 1e-6));
        if (n > max_catch_up_) {
            n = max_catch_up_;
            pending_ = 0;
        } else {
            pending_ -= n;
        }
        return n * speed;
    }

    // Seconds of real time until the next due step (without time lapse), for waiting in the main loop.
    double until_next() const { return (1.0 - pending_) / hz_; }

    void step() { ++tick_; }
    std::uint64_t tick() const { return tick_; }
    double hz() const { return hz_; }
    double seconds() const { return static_cast<double>(tick_) / hz_; }

    // Whoever lives shorter than the time source unregisters again (JumpSubscription).
    ListenerId on_jump(std::function<void(const Timeline&)> listener) {
        listeners_.emplace_back(++last_id_, std::move(listener));
        return last_id_;
    }
    void remove_listener(ListenerId id) {
        for (std::size_t i = 0; i < listeners_.size(); ++i)
            if (listeners_[i].first == id) {
                listeners_.erase(listeners_.begin() + static_cast<std::ptrdiff_t>(i));
                return;
            }
    }
    Jump why() const { return why_; }  // reason of the last jump

    // Loading, skipping, scene change: new state, accumulated time is discarded, everybody realigns.
    // If the game keeps its own counter (it jumps with every save), pass it in here.
    void jump(std::uint64_t tick, Jump why = Jump::Scene) {
        tick_ = tick;
        why_ = why;
        pending_ = 0;
        for (const auto& listener : listeners_) listener.second(*this);
    }

private:
    double hz_;
    double pending_ = 0;
    int max_catch_up_;
    std::uint64_t tick_ = 0;
    ListenerId last_id_ = 0;
    Jump why_ = Jump::Scene;
    std::vector<std::pair<ListenerId, std::function<void(const Timeline&)>>> listeners_;
};

// Registration that unregisters with its owner. Must end before the Timeline.
class JumpSubscription {
public:
    JumpSubscription(Timeline& timeline, std::function<void(const Timeline&)> listener)
        : timeline_(timeline), id_(timeline.on_jump(std::move(listener))) {}
    ~JumpSubscription() { timeline_.remove_listener(id_); }
    JumpSubscription(const JumpSubscription&) = delete;
    JumpSubscription& operator=(const JumpSubscription&) = delete;

private:
    Timeline& timeline_;
    Timeline::ListenerId id_;
};

}  // namespace re
