// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Performance display with made up frame times: steady, one long stutter, pause, clock jump, network and none, the
// picture at 640 x 480 and at 4K, and what a frame costs. ANVIL_PERF_PICTURE=<file.png> writes the three levels.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "re/launcher/canvas.h"
#include "re/launcher/performance.h"
#include "re/perf.h"
#include "re/test.h"

using re::perf::Display;
using re::perf::Level;
using re::test::check;

namespace {

constexpr double kFrame = 1.0 / 60;

// count frames of the given length, the clock running on in now.
void run(Display& d, double& now, int count, double seconds = kFrame) {
    for (int i = 0; i < count; ++i) d.frame(now += seconds);
}

bool near(double a, double b, double by) {
    return std::fabs(a - b) <= by;
}

std::string joined(const Display& d) {
    std::string out;
    for (const std::string& line : d.lines()) out += line + "|";
    return out;
}

Display small_display() {
    Display d;
    d.set_level(Level::Small);
    return d;
}

}  // namespace

RE_TEST(perf_steady) {
    Display d = small_display();
    check(joined(d) == "-- fps|", "before the first numbers: " + joined(d));
    double now = 100;
    run(d, now, 300);
    check(near(d.stats().fps, 60, 0.5) && near(d.stats().median_ms, 16.67, 0.1) && near(d.stats().worst_ms, 16.67, 0.1),
          "60 frames of 16.7 ms");
    check(joined(d) == "60 fps|", "no network, no latency: " + joined(d));
}

RE_TEST(perf_one_long_stutter) {
    Display d = small_display();
    double now = 0;
    run(d, now, 200);
    run(d, now, 1, 0.5);
    run(d, now, 60);
    check(near(d.stats().median_ms, 16.67, 0.1), "one stutter leaves the median");
    // 260 frames, the slowest 1 % are two: 500 and 16.7 ms
    check(near(d.stats().worst_ms, (500 + 16.67) / 2, 1), "worst 1 % " + std::to_string(d.stats().worst_ms));
    run(d, now, 400);  // more than five seconds later
    check(near(d.stats().worst_ms, 16.67, 0.1), "the stutter leaves the window");
}

RE_TEST(perf_pause_and_clock_jump) {
    Display d = small_display();
    double now = 50;
    run(d, now, 200);
    run(d, now, 1, 30.0);  // pause or loading
    run(d, now, 60);
    check(near(d.stats().worst_ms, 16.67, 0.1) && near(d.stats().fps, 60, 0.5), "a pause is no frame");
    now -= 1000;  // the clock goes back
    run(d, now, 60);
    check(near(d.stats().worst_ms, 16.67, 0.1) && near(d.stats().fps, 60, 0.5), "clock back");
    now += 3600;
    run(d, now, 60, kFrame * 2);
    check(near(d.stats().fps, 30, 0.5) && near(d.stats().worst_ms, 33.33, 0.1), "clock an hour ahead, then 30 fps");
}

RE_TEST(perf_latency) {
    Display d = small_display();
    double now = 0;
    d.peer("Anna", -1);
    run(d, now, 60);
    check(joined(d) == "60 fps  -- ms|", "network, latency missing: " + joined(d));
    d.peer("Anna", 12);
    d.peer("Ben", 80);
    run(d, now, 30);
    check(joined(d) == "60 fps  80 ms|", "small: the worst of all: " + joined(d));
    run(d, now, 240);  // nothing reported for four seconds
    check(joined(d) == "60 fps  -- ms|", "an old value is unknown: " + joined(d));
    d.no_network();
    run(d, now, 30);
    check(joined(d) == "60 fps|", "single player again: " + joined(d));
}

RE_TEST(perf_detailed_and_packets) {
    Display d;
    d.set_level(Level::Detailed);
    double now = 0;
    for (int i = 0; i < 180; ++i) {
        d.peer("Zo\xC3\xAB_1", 42);
        d.peer("", -1);
        d.packets(static_cast<std::uint64_t>(i) / 6, static_cast<std::uint64_t>(i) / 3, 2);
        run(d, now, 1);
    }
    const std::string got = joined(d);
    check(got == "60 fps  16.7 ms|1% 16.7 ms|zo?_1  42 ms|ping  -- ms|out 10/s  in 20/s|lost 2|", got);
    d.drop_peer("");
    d.packets(0, 0);  // a new session: totals start again, lost unknown
    run(d, now, 20);
    check(joined(d) == "60 fps  16.7 ms|1% 16.7 ms|zo?_1  42 ms|", "after a new session: " + joined(d));
}

RE_TEST(perf_numbers_change_at_most_four_times_a_second) {
    Display d = small_display();
    double now = 0;
    std::uint32_t first = 0, last = 0;
    for (int i = 0; i < 600; ++i) {
        d.frame(now += (i % 7) * 0.004 + 0.01);  // an unsteady game
        const re::perf::Image* image = d.image(640, 480);
        if (i == 0) first = image->revision;
        last = image->revision;
    }
    check(last - first >= 2 && last - first <= static_cast<std::uint32_t>(now * 4) + 1,
          std::to_string(last - first) + " pictures in " + std::to_string(now) + " s");
}

RE_TEST(perf_off_key_and_allowed) {
    Display d;
    double now = 0;
    run(d, now, 100);
    check(!d.image(640, 480) && d.lines().empty() && d.stats().fps == 0, "off: nothing is measured or shown");
    check(!d.key(re::perf::kKey, false) && !d.key(re::kVkF10, true) && d.level() == Level::Off, "other keys");
    check(d.key(re::perf::kKey, true) && d.level() == Level::Small, "Ctrl+F11: small");
    check(d.key(re::perf::kKey, true) && d.level() == Level::Detailed, "detailed");
    check(d.key(re::perf::kKey, true) && d.level() == Level::Off, "off again");
    d.set_level(Level::Detailed);
    d.set_allowed(false);
    run(d, now, 100);
    check(!d.image(640, 480) && !d.key(re::perf::kKey, true) && d.stats().fps == 0, "test run: never shown");
    check(re::perf::level_from("detailed") == Level::Detailed && re::perf::level_from("x") == Level::Off,
          "level names");
    check(re::perf::corner_from("bottom_left") == re::perf::Corner::BottomLeft &&
              re::perf::corner_from("") == re::perf::Corner::TopRight,
          "corner names");
}

RE_TEST(perf_picture_fits_the_window) {
    Display d;
    d.set_level(Level::Detailed);
    double now = 0;
    for (int i = 0; i < 4; ++i) d.peer("abcdefghijklmnop" + std::to_string(i), 1234);
    run(d, now, 120);
    const int sizes[][3] = {{640, 480, 1}, {1280, 720, 2}, {1920, 1080, 3}, {3840, 2160, 6}};
    for (const auto& s : sizes) {
        for (int c = 0; c < 4; ++c) {
            d.set_corner(static_cast<re::perf::Corner>(c));
            const re::perf::Image* i = d.image(s[0], s[1]);
            check(i->scale == s[2], "scale at " + std::to_string(s[1]) + " lines: " + std::to_string(i->scale));
            check(i->x >= 0 && i->y >= 0 && i->x + i->width * i->scale <= s[0] && i->y + i->height * i->scale <= s[1],
                  "inside the window");
        }
    }
    const re::perf::Image* i = d.image(120, 480);
    check(i->scale == 1, "a narrow window");
}

RE_TEST(perf_blend) {
    const std::uint32_t pixels[] = {0xFFFF0000u, 0x00FF0000u, 0x80FFFFFFu};
    re::perf::Image image;
    image.pixels = pixels;
    image.width = 3, image.height = 1, image.x = 1, image.y = 0, image.scale = 2;
    std::vector<std::uint32_t> frame(8 * 3, 0xFF000000u);
    re::perf::blend(image, frame.data(), 6, 3, 8);
    check(frame[0] == 0xFF000000u && frame[1] == 0xFFFF0000u && frame[2] == 0xFFFF0000u, "opaque, enlarged");
    check(frame[3] == 0xFF000000u && frame[8 + 1] == 0xFFFF0000u, "clear, second row");
    check((frame[5] & 0xFF) > 0x70 && (frame[5] & 0xFF) < 0x90, "half");
    check(frame[6] == 0xFF000000u && frame[16 + 1] == 0xFF000000u, "clipped, and only two rows");
}

RE_TEST(perf_launcher_and_menu) {
    re::launcher::Model model;
    model.add_page("video", "Video");
    re::launcher::add_performance_display(model, "video", "game", "display");
    check(model.value("performance_display") == "off" && model.value("performance_corner") == "top_right", "defaults");
    check(!model.disabled_reason(*model.find("performance_corner")).empty(), "no corner while off");
    check(model.set("performance_display", "small"), "set");
    check(model.disabled_reason(*model.find("performance_corner")).empty(), "corner once on");

    re::menu::Menu menu(re::perf::menu_entries("video", "display"), {});
    std::string written;
    menu.open();
    menu.nav(re::menu::Nav::Right);
    menu.save({nullptr, [&](const char* section, const char* key, const std::string& v) {
                   written += std::string(section) + "." + key + "=" + v + ";";
               }});
    check(written == "display.performance_display=small;", written);
}

// Under 0.2 ms per frame in a release build, measured with the detailed level and a software blend at 640 x 480.
RE_TEST(perf_cost) {
    std::vector<std::uint32_t> frame(640 * 480, 0xFF203040u);
    constexpr int kFrames = 2000;
    for (const Level level : {Level::Off, Level::Detailed}) {
        Display d;
        d.set_level(level);
        double now = 0;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < kFrames; ++i) {
            d.peer("anna", 40);
            d.peer("ben", 90);
            d.packets(static_cast<std::uint64_t>(i), static_cast<std::uint64_t>(i), 0);
            d.frame(now += kFrame);
            if (const re::perf::Image* image = d.image(640, 480)) re::perf::blend(*image, frame.data(), 640, 480, 640);
        }
        const double us =
            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / kFrames;
        std::printf("  perf %s: %.2f us per frame\n", level == Level::Off ? "off" : "detailed", us);
#ifdef NDEBUG
        check(us < 200, "under 0.2 ms per frame: " + std::to_string(us) + " us");
#endif
    }
}

// The three levels side by side over a picture, for the handbook and the README.
RE_TEST(perf_pictures) {
    const char* file = std::getenv("ANVIL_PERF_PICTURE");
    if (!file) return;
    re::launcher::Picture out;
    out.width = 640 * 3, out.height = 200;
    out.argb.resize(static_cast<std::size_t>(out.width) * out.height);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            const bool sky = y < 110;
            out.argb[static_cast<std::size_t>(y) * out.width + x] =
                x % 640 < 2 ? 0xFF000000u
                : sky       ? 0xFF86B4E0u
                            : ((x / 40 + y / 40) % 2 ? 0xFF5A7A3Au : 0xFF4E6C32u);
        }
    for (int column = 0; column < 3; ++column) {
        Display d;
        d.set_level(static_cast<Level>(column));
        d.set_corner(re::perf::Corner::TopLeft);
        double now = 0;
        for (int i = 0; i < 240; ++i) {
            if (column) d.peer("anna", 38);
            if (column) d.peer("ben", 134);
            d.packets(static_cast<std::uint64_t>(i) / 6, static_cast<std::uint64_t>(i) / 6, column == 2 ? 3 : -1);
            d.frame(now += i % 47 == 0 ? 0.045 : i % 13 == 0 ? 0.022 : kFrame);
        }
        if (const re::perf::Image* image = d.image(640, 480)) {
            re::perf::Image moved = *image;
            moved.x += 640 * column;
            moved.scale = 2;  // larger than in the game, to be readable on a web page
            re::perf::blend(moved, out.argb.data(), out.width, out.height, out.width);
        }
    }
    const std::string png = re::launcher::ui::encode_png(out);
    std::FILE* f = std::fopen(file, "wb");
    check(f && std::fwrite(png.data(), 1, png.size(), f) == png.size(), "write the picture");
    if (f) std::fclose(f);
}
