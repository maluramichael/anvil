// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Mapping of the virtual area to the screen and of the mouse back: one factor for both
// axes, integer with a 10 % rule (round up as long as at most 10 % stick out) and a 25 % limit (never shrink by more
// than a quarter), origin on whole pixels. Source: re-sacredgold make_ui_scale, re-gruntz fit_view.
#pragma once
#include <cmath>

namespace re {

struct Fit {
    float scale = 1;
    float x = 0, y = 0;  // top left corner of the picture on the screen, negative when rounding up

    float to_virtual_x(float screen_x) const { return (screen_x - x) / scale; }
    float to_virtual_y(float screen_y) const { return (screen_y - y) / scale; }
};

// max_scale 0: no limit. allow_crop false for areas that carry display or buttons right up to the edge (fixed
// menus): then it never rounds up such that something gets cut off.
inline Fit fit(int screen_w, int screen_h, int virt_w, int virt_h, bool integer_scale, float max_scale = 0,
               bool allow_crop = true) {
    Fit f;
    if (screen_w <= 0 || screen_h <= 0 || virt_w <= 0 || virt_h <= 0) return f;
    const float sx = static_cast<float>(screen_w) / virt_w, sy = static_cast<float>(screen_h) / virt_h;
    float s = sx < sy ? sx : sy;
    if (max_scale > 0 && s > max_scale) s = max_scale;
    if (integer_scale && s >= 1) {
        const float down = std::floor(s), up = std::floor(s + 0.5f);
        const float slack = allow_crop ? 1.1f : 1.0f;
        const bool fits = virt_w * up <= screen_w * slack && virt_h * up <= screen_h * slack;
        const float whole = up > down && fits ? up : down;
        if (whole >= 0.75f * s) s = whole;
    }
    f.scale = s;
    f.x = std::floor((screen_w - virt_w * s) * 0.5f);
    f.y = std::floor((screen_h - virt_h * s) * 0.5f);
    return f;
}

namespace detail {

// The largest requested whole factor that fits both axes, or zero when none is requested or fits.
inline int fixed_zoom_factor(int screen_w, int screen_h, int virt_w, int virt_h, int zoom) {
    if (zoom <= 0 || screen_w <= 0 || screen_h <= 0 || virt_w <= 0 || virt_h <= 0) return 0;
    const int across = screen_w / virt_w, down = screen_h / virt_h;
    const int limit = across < down ? across : down;
    return zoom < limit ? zoom : limit;
}

}  // namespace detail

// Use drawable dimensions in physical pixels. Zero uses the same rules as fit(). A fixed choice never crops and
// falls back to fractional fitting only when the window is too small for 1x.
inline Fit fit_zoom(int screen_w, int screen_h, int virt_w, int virt_h, bool integer_scale, int zoom,
                    bool allow_crop = true) {
    if (zoom <= 0) return fit(screen_w, screen_h, virt_w, virt_h, integer_scale, 0, allow_crop);
    const int factor = detail::fixed_zoom_factor(screen_w, screen_h, virt_w, virt_h, zoom);
    return fit(screen_w, screen_h, virt_w, virt_h, false, static_cast<float>(factor));
}

}  // namespace re
