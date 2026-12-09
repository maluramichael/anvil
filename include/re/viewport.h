// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// How the game image gets into the window or onto the screen: position, size, borders. Pure arithmetic without a
// window, so it builds everywhere and is tested in tests/test_viewport.cpp.
#pragma once
#include <cstdint>
#include <vector>

namespace re {

struct ViewRect {
    int x = 0, y = 0, w = 0, h = 0;
};

// Centers an image of src_w x src_h in dst_w x dst_h and keeps the aspect ratio. integer: whole-number factor, rounded
// to the nearest factor as long as the image overshoots the area by at most about 10 % (then only borders are cut off
// and x/y become negative), otherwise rounded down. If rounding down would cost more than a quarter (factor below
// 0.75 of the possible one) or not even 1x fits, the image is fitted fractionally as without integer.
ViewRect fit_view(int src_w, int src_h, int dst_w, int dst_h, bool integer);

// Blurred border fill: the image averaged to 32x24, darkened and stretched linearly to out_w x out_h (pixels
// 0x00RRGGBB). Drawn over the whole area, with the sharp image on top.
void make_backdrop(const uint32_t* src, int src_w, int src_h, int out_w, int out_h, std::vector<uint32_t>& out);

}  // namespace re
