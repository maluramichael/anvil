// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/file.h"
#include "re/test.h"
#include "re/window_placement.h"

namespace {

using re::Rect;
using re::test::check;

bool matches(const Rect& rect, int left, int top, int right, int bottom) {
    return rect.left == left && rect.top == top && rect.right == right && rect.bottom == bottom;
}

}  // namespace

RE_TEST(game_window_placement) {
    const std::string file = "game-window-placement.ini";
    check(re::write_file(file, "[game]\nmode=borderless\n"), "game settings fixture");

    const re::WindowPlacement saved{{-1100, 100, -500, 500}, 96, true};
    re::WindowPlacementFile store(file.c_str(), true);
    check(!store.saved(), "existing game settings have no placement yet");
    store.remember(saved, re::WindowMode::Windowed);
    store.remember({{0, 0, 1920, 1080}, 96, false}, re::WindowMode::Borderless);
    store.remember({{0, 0, 1280, 720}, 96, false}, re::WindowMode::Exclusive);
    check(store.save(), "save the last normal bounds and the maximized flag");

    re::WindowPlacementFile restarted(file.c_str(), true);
    const auto normal = restarted.saved();
    check(normal && matches(normal->bounds, -1100, 100, -500, 500) && normal->dpi == 96 && normal->maximized,
          "round trip uses the windowed state, even when quitting fullscreen");
    if (!normal) return;

    const re::WindowScreen primary{{0, 40, 1000, 740}, 144};
    const re::WindowScreen external{{-1280, 0, 0, 720}, 96};
    const auto same_screen = re::restore_window_placement(*normal, {primary, external});
    check(matches(same_screen.bounds, -1100, 100, -500, 500) && same_screen.maximized,
          "negative coordinates on a connected screen are valid");

    const auto moved = re::restore_window_placement(*normal, {primary});
    check(matches(moved.bounds, 50, 90, 950, 690) && moved.maximized,
          "an absent screen falls back to the primary work area, scaled from 96 to 144 DPI");

    const auto smaller = re::restore_window_placement(*normal, {{{-1280, 0, -600, 450}, 144}, primary});
    check(matches(smaller.bounds, -1280, 0, -600, 450), "resized work area clamps the whole window");

    const auto explicit_size = re::restore_window_placement(*normal, {primary, external}, {0, 0, 500, 300});
    check(matches(explicit_size.bounds, -1100, 100, -600, 400) && !explicit_size.maximized,
          "an explicit startup size keeps the location and wins over a saved maximized state");
    const auto oversize = re::restore_window_placement(*normal, {primary}, {0, 0, 1280, 800});
    check(matches(oversize.bounds, 0, 40, 1280, 840),
          "an oversized explicit request keeps its size and its top-left stays reachable");

    re::WindowPlacementFile disabled(file.c_str(), false);
    check(!disabled.saved(), "a hidden or background test does not restore placement");
    disabled.remember({{10, 10, 310, 210}, 96, false}, re::WindowMode::Windowed);
    check(disabled.save(), "disabled persistence is a no-op");
    std::string content;
    check(re::read_file(file, &content) && content.find("mode=borderless") != std::string::npos,
          "unrelated game settings survive");
    const auto after_disabled = re::WindowPlacementFile(file.c_str(), true).saved();
    check(after_disabled && matches(after_disabled->bounds, -1100, 100, -500, 500) && after_disabled->maximized,
          "disabled runs leave the saved window untouched");

    restarted.remember({{100, 120, 1100, 840}, 144, false}, re::WindowMode::Windowed, true);
    check(restarted.save(), "save a fixed window's new position");
    const auto fixed = re::WindowPlacementFile(file.c_str(), true).saved();
    check(fixed && matches(fixed->bounds, 100, 120, 700, 520) && fixed->dpi == 96 && fixed->maximized,
          "fixed size updates position while keeping the dimensions, DPI and show state from Automatic");

    check(re::write_file(file, "[game-window]\nleft=10\ntop=10\nright=5\nbottom=100\ndpi=96\n"), "malformed fixture");
    check(!re::WindowPlacementFile(file.c_str(), true).saved(), "invalid bounds fall back to default startup");
    check(re::remove_file(file), "remove the placement fixture");
}
