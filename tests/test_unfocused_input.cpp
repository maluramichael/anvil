// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <vector>

#include "../win32/unfocused_input.h"
#include "re/launcher/standard.h"
#include "re/menu_standard.h"
#include "re/sdl/window.h"
#include "re/test.h"
#include "re/win32/window.h"

RE_TEST(unfocused_gameplay_input) {
    using namespace re;
    using re::test::check;
    constexpr auto* key = settings::kUnfocusedInputKey;
    constexpr bool win32_support = win32::Window::supports_unfocused_input();
    constexpr bool sdl_support = sdl::Window::supports_unfocused_input();
    check(win32_support && !sdl_support, "only the native Windows backend offers unfocused play");

    launcher::Model model;
    launcher::add_standard_page(model, "controls");
    std::vector<menu::Entry> rows;
    launcher::add_unfocused_input(model, "game", "input", sdl_support);
    menu::add_unfocused_input_entry(rows, "input", sdl_support);
    check(model.controls().empty() && rows.empty(), "unsupported backends hide both controls");

    launcher::add_unfocused_input(model, "game", "input", win32_support);
    menu::add_unfocused_input_entry(rows, "input", win32_support);
    const auto* control = model.find(key);
    check(control && control->value == "0" && control->ini.front().key == key &&
              control->help == "Keys typed in other apps also control the game.",
          "launcher checkbox is off and explains the effect");
    menu::Menu in_game(rows, {});
    check(in_game.value(key) == 0, "menu toggle is off");
    std::vector<std::string> drawn;
    const menu::Canvas canvas{[](int, int, int, int, std::uint32_t) {},
                              [&](int, int, const std::string& text, std::uint32_t) { drawn.push_back(text); },
                              [](const std::string& text) { return static_cast<int>(text.size()); }};
    in_game.open();
    in_game.draw(canvas, 320, 200);
    check(drawn == std::vector<std::string>{"Controls", settings::kUnfocusedInputLabel, "off",
                                            "Keys typed in other apps", "also control the game."},
          "menu draws the label and both lines of the warning without a game-specific hook");
    in_game.nav(menu::Nav::Activate);
    bool wrote = false;
    in_game.save({{}, [&](const char* section, const char* entry, const std::string& value) {
                      wrote = std::string(section) == "input" && std::string(entry) == key && value == "1";
                  }});
    check(wrote, "menu saves the same INI setting as the launcher");

    bool held = true;
    std::vector<int> asked;
    const auto poll = [&](int vk) {
        asked.push_back(vk);
        return held;
    };
    const auto down = [&](bool enabled, int vk) {
        return win32::detail::unfocused_key_down(enabled, vk, {kVkF8, kVkF5, kVkF9}, poll);
    };
    check(!down(false, 'W'), "disabled input is neutral");
    for (const int vk : {kVkF8, kVkF5, kVkF9, kVkEscape, kVkLButton}) check(!down(true, vk), "reserved key is neutral");
    check(asked.empty(), "off and reserved keys never reach the system query");
    check(down(true, 'W') && asked == std::vector<int>{'W'}, "only the requested bound gameplay key is queried");
    held = false;
    check(!down(true, 'W'), "release is visible on the next query");
    held = true;
    check(!down(true, kVkReturn) && !down(true, kVkMenu), "Alt+Enter is excluded as a chord");
    check(win32::detail::unfocused_key_down(true, kVkReturn, {}, [](int vk) { return vk == kVkReturn; }),
          "Enter alone can still be a gameplay binding");
}
