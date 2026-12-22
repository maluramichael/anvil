// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/viewport.h"

#include <cmath>

namespace re {

ViewRect fit_view(int src_w, int src_h, int dst_w, int dst_h, bool integer) {
    ViewRect r;
    if (src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) return r;
    const double sx = double(dst_w) / src_w, sy = double(dst_h) / src_h;
    const double s = sx < sy ? sx : sy;
    // Integer: 1.875 (1600x900) becomes 2 instead of 1, 2.25 (1920x1080) stays 2. If rounding down would shrink the
    // image by more than a quarter (1.6 at 1366x768 would become 1), it is fitted fractionally (25 % limit).
    int k = 0;
    if (integer && s >= 1) {
        const double up = std::floor(s + 0.5);
        const bool fits = src_w * up <= dst_w * 1.1 && src_h * up <= dst_h * 1.1;
        k = int(up > std::floor(s) && fits ? up : std::floor(s));
        if (k < 0.75 * s) k = 0;
    }
    if (k > 0) {
        r.w = src_w * k;
        r.h = src_h * k;
    } else if (int64_t(dst_w) * src_h <= int64_t(dst_h) * src_w) {
        // Compared by cross product: no rounding error for equal aspect ratios.
        r.w = dst_w;
        r.h = int((int64_t(dst_w) * src_h + src_w / 2) / src_w);
    } else {
        r.h = dst_h;
        r.w = int((int64_t(dst_h) * src_w + src_h / 2) / src_h);
    }
    r.x = (dst_w - r.w) / 2;
    r.y = (dst_h - r.h) / 2;
    return r;
}

// NOLINTNEXTLINE(readability-function-size): see viewport.h.
void window_to_image(const ViewRect& r, int src_w, int src_h, int px, int py, int& x, int& y) {
    const auto map = [](int p, int origin, int size, int src) {
        if (size <= 0 || src <= 0 || p < origin) return 0;
        const int64_t v = (2 * (int64_t(p) - origin) + 1) * src / (2 * int64_t(size));
        return v < src ? int(v) : src - 1;
    };
    x = map(px, r.x, r.w, src_w);
    y = map(py, r.y, r.h, src_h);
}

void make_backdrop(const uint32_t* src, int src_w, int src_h, int out_w, int out_h, std::vector<uint32_t>& out) {
    constexpr int kW = 32, kH = 24;
    // Darkened to 35 %: the borders should continue the image, not compete with it.
    constexpr int kDim = 90;  // out of 256
    out.assign(size_t(out_w > 0 ? out_w : 0) * size_t(out_h > 0 ? out_h : 0), 0);
    if (!src || src_w <= 0 || src_h <= 0 || out_w <= 0 || out_h <= 0) return;
    int small[kH][kW][3];
    for (int by = 0; by < kH; ++by) {
        for (int bx = 0; bx < kW; ++bx) {
            const int x0 = bx * src_w / kW, x1 = (bx + 1) * src_w / kW > x0 ? (bx + 1) * src_w / kW : x0 + 1;
            const int y0 = by * src_h / kH, y1 = (by + 1) * src_h / kH > y0 ? (by + 1) * src_h / kH : y0 + 1;
            long sum[3] = {0, 0, 0};
            long n = 0;
            for (int y = y0; y < y1 && y < src_h; ++y) {
                for (int x = x0; x < x1 && x < src_w; ++x) {
                    const uint32_t p = src[size_t(y) * src_w + x];
                    sum[0] += (p >> 16) & 0xff, sum[1] += (p >> 8) & 0xff, sum[2] += p & 0xff;
                    ++n;
                }
            }
            for (int c = 0; c < 3; ++c) small[by][bx][c] = n ? int(sum[c] / n) * kDim / 256 : 0;
        }
    }
    // Stretched linearly, pixel centers mapped onto each other; fixed point with 8 fraction bits.
    for (int y = 0; y < out_h; ++y) {
        int fy = int((int64_t(2 * y + 1) * kH * 256 / (2 * out_h))) - 128;
        if (fy < 0) fy = 0;
        int y0 = fy >> 8, wy = fy & 0xff;
        if (y0 >= kH - 1) y0 = kH - 1, wy = 0;
        const int y1 = y0 + (wy ? 1 : 0);
        for (int x = 0; x < out_w; ++x) {
            int fx = int((int64_t(2 * x + 1) * kW * 256 / (2 * out_w))) - 128;
            if (fx < 0) fx = 0;
            int x0 = fx >> 8, wx = fx & 0xff;
            if (x0 >= kW - 1) x0 = kW - 1, wx = 0;
            const int x1 = x0 + (wx ? 1 : 0);
            uint32_t p = 0;
            for (int c = 0; c < 3; ++c) {
                const int top = small[y0][x0][c] * (256 - wx) + small[y0][x1][c] * wx;
                const int bot = small[y1][x0][c] * (256 - wx) + small[y1][x1][c] * wx;
                const int v = (top * (256 - wy) + bot * wy) >> 16;
                p |= uint32_t(v) << (16 - 8 * c);
            }
            out[size_t(y) * out_w + x] = p;
        }
    }
}

}  // namespace re
