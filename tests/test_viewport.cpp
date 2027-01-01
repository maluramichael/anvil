// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Display arithmetic: whole-number magnification with the 10 % rule, fitting, blurred borders.
#include <string>
#include <vector>

#include "re/scale.h"
#include "re/test.h"
#include "re/viewport.h"

using re::test::check;

namespace {

bool is(const re::ViewRect& r, int x, int y, int w, int h) {
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

std::string str(const re::ViewRect& r) {
    return std::to_string(r.x) + "," + std::to_string(r.y) + " " + std::to_string(r.w) + "x" + std::to_string(r.h);
}

}  // namespace

RE_TEST(viewport_fit) {
    re::ViewRect r = re::fit_view(640, 480, 1920, 1080, true);
    check(is(r, 320, 60, 1280, 960), "1920x1080 integer: 2x centered (" + str(r) + ")");
    r = re::fit_view(640, 480, 1600, 900, true);
    check(is(r, 160, -30, 1280, 960), "1600x900: 1.875 rounded up to 2x, 60 rows cut off (" + str(r) + ")");
    r = re::fit_view(640, 480, 1366, 768, true);
    check(is(r, 171, 0, 1024, 768),
          "1366x768: 2x would overshoot by 25 %, 1x would be 37 % smaller, so fitted (" + str(r) + ")");
    r = re::fit_view(640, 480, 1280, 800, true);
    check(is(r, 106, 0, 1067, 800),
          "1280x800: 2x would overshoot by 20 %, 1x would be 40 % smaller, so fitted (" + str(r) + ")");
    r = re::fit_view(640, 480, 1920, 1200, true);
    check(is(r, 320, 120, 1280, 960), "1920x1200: 2.5 rounded down to 2x, only 20 % smaller (" + str(r) + ")");
    r = re::fit_view(640, 480, 3840, 2160, true);
    check(is(r, 640, 120, 2560, 1920), "3840x2160: 4.5 becomes 4x, 5x would overshoot (" + str(r) + ")");
    r = re::fit_view(640, 480, 2560, 1440, true);
    check(is(r, 320, 0, 1920, 1440), "2560x1440: exactly 3x (" + str(r) + ")");
    r = re::fit_view(640, 480, 400, 300, true);
    check(is(r, 0, 0, 400, 300), "smaller than 1x: fitted (" + str(r) + ")");
    r = re::fit_view(640, 480, 1920, 1080, false);
    check(is(r, 240, 0, 1440, 1080), "fit: 1440x1080 with borders left and right (" + str(r) + ")");
    r = re::fit_view(640, 480, 0, 0, true);
    check(is(r, 0, 0, 0, 0), "empty area: empty rectangle");
}

RE_TEST(viewport_fixed_zoom) {
    const auto test_zoom = [](int width, int height, int zoom, int x, int y, int w, int h, float factor) {
        const auto rect = re::fit_view(640, 480, width, height, true, zoom);
        check(is(rect, x, y, w, h), "fixed viewport: " + str(rect));
        const auto fit = re::fit_zoom(width, height, 640, 480, true, zoom);
        check(fit.scale == factor && fit.x == x && fit.y == y, "fixed scale and origin: " + std::to_string(zoom));
    };
    test_zoom(1600, 900, 0, 160, -30, 1280, 960, 2);
    test_zoom(1601, 901, 1, 480, 210, 640, 480, 1);
    test_zoom(1600, 900, 4, 480, 210, 640, 480, 1);
    test_zoom(1920, 1080, 3, 320, 60, 1280, 960, 2);
    test_zoom(2560, 1440, 4, 320, 0, 1920, 1440, 3);
    test_zoom(3840, 2160, 4, 640, 120, 2560, 1920, 4);
    test_zoom(320, 240, 1, 0, 0, 320, 240, 0.5f);
    const auto rect = re::fit_view(640, 480, 1601, 901, false, 1);
    int sx = 0, sy = 0;
    re::window_to_image(rect, 640, 480, rect.x + 123, rect.y + 45, sx, sy);
    check(sx == 123 && sy == 45, "1x maps each physical pixel to exactly one source pixel");
}

RE_TEST(viewport_window_to_image) {
    // Factor 1.5 with a border: the image starts at 160, 0. Each window pixel is the image pixel under its centre.
    const re::ViewRect r = {160, 0, 960, 720};
    const int want[][4] = {{160 + 149, 74, 99, 49},
                           {160 + 150, 75, 100, 50},
                           {160 + 151, 76, 101, 51},
                           {0, -5, 0, 0},
                           {5000, 5000, 639, 479}};
    for (const auto& c : want) {
        int x = -1, y = -1;
        re::window_to_image(r, 640, 480, c[0], c[1], x, y);
        check(x == c[2] && y == c[3], "window " + std::to_string(c[0]) + "," + std::to_string(c[1]) + " is image " +
                                          std::to_string(x) + "," + std::to_string(y));
    }
    int x = -1, y = -1;
    re::window_to_image(re::ViewRect{}, 640, 480, 10, 10, x, y);
    check(x == 0 && y == 0, "empty rectangle: 0,0");
}

RE_TEST(viewport_backdrop) {
    // Image: red on the left, blue on the right.
    std::vector<uint32_t> img(640 * 480);
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 640; ++x) img[size_t(y) * 640 + x] = x < 320 ? 0x00c80000u : 0x000000c8u;
    std::vector<uint32_t> backdrop;
    re::make_backdrop(img.data(), 640, 480, 160, 90, backdrop);
    check(backdrop.size() == 160u * 90u, "backdrop has the requested size");
    const uint32_t left = backdrop[45 * 160 + 2], right = backdrop[45 * 160 + 157];
    check(((left >> 16) & 0xff) > 40 && ((left >> 16) & 0xff) < 100 && (left & 0xff) == 0,
          "left border dark red (" + std::to_string((left >> 16) & 0xff) + ")");
    check((right & 0xff) > 40 && ((right >> 16) & 0xff) == 0, "right border dark blue");
    re::make_backdrop(nullptr, 640, 480, 4, 4, backdrop);
    check(backdrop.size() == 16u && backdrop[0] == 0, "no source: black backdrop");
}
