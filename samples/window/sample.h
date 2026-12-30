// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The smallest program with a software picture: one window, one picture, all display modes. The tests drive it too.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "re/perf.h"
#include "re/window.h"

namespace window_sample {

constexpr int kWidth = 320, kHeight = 240;

// Squares of 20 pixels in a white frame of one pixel: a missing edge or a wrong factor is seen at once.
inline std::vector<std::uint32_t> test_picture() {
    std::vector<std::uint32_t> pixels;
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            const bool edge = x == 0 || y == 0 || x == kWidth - 1 || y == kHeight - 1;
            const bool light = (x / 20 + y / 20) % 2 == 0;
            const std::uint32_t shade = light ? 0x60 : 0x20;
            const std::uint32_t color = shade << 16 | std::uint32_t(x * 200 / kWidth) << 8 | std::uint32_t(y);
            pixels.push_back(edge ? 0xFFFFFFFFu : 0xFF000000u | color);
        }
    }
    return pixels;
}

// Alt+Enter: window and exclusive full screen. 1, 2, 3: window, borderless, exclusive. I: whole factors on and off.
// B: borders blurred or black. Esc: end.
class Sample {
public:
    Sample() : window_("anvil window sample", kWidth * 2, kHeight * 2, options()), pixels_(test_picture()) {
        window_.set_content_size(kWidth, kHeight);
        window_.set_fullscreen_kind(re::WindowMode::Exclusive);
        performance_.set_level(re::perf::Level::Detailed);
        performance_.set_allowed(!window_.background());
        window_.set_overlay(&performance_);
    }

    re::Window& window() { return window_; }

    // false: the window was closed.
    bool frame() {
        if (!window_.pump_messages()) return false;
        for (const re::WindowEvent& e : window_.take_events())
            if (e.type == re::WindowEvent::Type::KeyDown && !e.repeat) on_key(e.key);
        show_state();
        performance_.frame();
        window_.present(pixels_.data(), kWidth, kHeight);
        return true;
    }

private:
    static re::WindowOptions options() {
        re::WindowOptions o;
        o.events = true;
        return o;
    }

    void on_key(int key) {
        if (key == '1') window_.set_mode(re::WindowMode::Windowed);
        if (key == '2') window_.set_mode(re::WindowMode::Borderless);
        if (key == '3') window_.set_mode(re::WindowMode::Exclusive);
        if (key == 'I') integer_ = !integer_;
        if (key == 'B') blur_ = !blur_;
        window_.set_presentation(integer_, blur_);
    }

    void show_state() {
        const char* const names[] = {"window", "borderless", "exclusive"};
        std::string title = std::string("anvil window sample: ") + names[int(window_.mode())] + ", " +
                            std::to_string(window_.width()) + " x " + std::to_string(window_.height());
        if (window_.exclusive_width() > 0) title += ", display mode set";
        if (title == title_) return;
        title_ = title;
        window_.set_title(title_);
    }

    re::perf::Display performance_;
    re::Window window_;
    std::vector<std::uint32_t> pixels_;
    std::string title_;
    bool integer_ = true, blur_ = true;
};

}  // namespace window_sample
