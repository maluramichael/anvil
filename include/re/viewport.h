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
// Pass physical drawable pixels. A positive zoom selects the largest whole factor up to that value that fits
// without cropping. If even 1x is too large, fit fractionally. Zero keeps the automatic rules above.
ViewRect fit_view(int src_w, int src_h, int dst_w, int dst_h, bool integer, int zoom = 0);

// The way back: which pixel of the image (src_w x src_h, shown in r) window pixel px, py shows, clamped to the image.
// Goes through the centre of the window pixel, like the nearest sampling that draws the image. Without the half pixel
// a click at a fractional factor lands up to one image pixel too far left or up.
// NOLINTNEXTLINE(readability-function-size): a pure mapping, its seven values are the whole input and output.
void window_to_image(const ViewRect& r, int src_w, int src_h, int px, int py, int& x, int& y);

// Blurred border fill: the image averaged to 32x24, darkened and stretched linearly to out_w x out_h (pixels
// 0x00RRGGBB). Drawn over the whole area, with the sharp image on top.
void make_backdrop(const uint32_t* src, int src_w, int src_h, int out_w, int out_h, std::vector<uint32_t>& out);

}  // namespace re
