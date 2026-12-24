// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// A picture in memory, as the launcher core hands it to a view.
#pragma once
#include <cstdint>
#include <vector>

namespace re {
namespace launcher {

// Top row first, pixels 0xAARRGGBB, width * height of them. Empty: there is no picture.
struct Picture {
    int width = 0, height = 0;
    std::vector<uint32_t> argb;

    bool empty() const {
        return width <= 0 || height <= 0 || argb.size() < static_cast<size_t>(width) * static_cast<size_t>(height);
    }
};

}  // namespace launcher
}  // namespace re
