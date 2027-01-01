// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#pragma once
#include <string>

namespace re {

// Client pixels. Zero in both dimensions means Automatic.
struct WindowSize {
    int width = 0, height = 0;

    constexpr bool automatic() const { return width == 0 && height == 0; }
    constexpr bool valid() const {
        return automatic() || (width >= 320 && width <= 16384 && height >= 200 && height <= 16384);
    }
    constexpr bool operator==(WindowSize other) const { return width == other.width && height == other.height; }
    constexpr bool operator!=(WindowSize other) const { return !(*this == other); }
};

inline constexpr WindowSize kWindowSizes[] = {{}, {1280, 720}, {1920, 1080}, {2560, 1440}};
inline constexpr int kWindowSizeCount = sizeof(kWindowSizes) / sizeof(*kWindowSizes);
inline constexpr char kWindowSizeLabel[] = "Window size";
inline constexpr char kWindowSizeDoesNotFit[] = "Size does not fit\nthis display.";

inline std::string window_size_text(WindowSize size, const char* separator = "x") {
    return std::to_string(size.width) + separator + std::to_string(size.height);
}

}  // namespace re
