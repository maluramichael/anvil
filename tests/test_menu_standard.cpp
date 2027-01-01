// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The standard tabs and shared rows of the F10 menu (re/menu_standard.h).
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "re/menu_standard.h"
#include "re/perf.h"
#include "re/test.h"

using re::test::check;
using namespace re::menu;

namespace {

std::string joined(const std::vector<std::string>& lines) {
    std::string all;
    for (const std::string& line : lines) all += " | " + line;
    return all;
}

std::vector<std::string> problems(const std::vector<Entry>& entries, const std::vector<std::string>& own = {}) {
    return standard_problems(entries.data(), entries.size(), own);
}

// Exactly one finding, and it names `what`.
void one(const std::vector<Entry>& entries, const std::string& what, const std::vector<std::string>& own = {}) {
    const std::vector<std::string> found = problems(entries, own);
    check(found.size() == 1 && found[0].find(what) != std::string::npos,
          "one finding with \"" + what + "\":" + joined(found));
}

void row(const Entry& e, const char* tab, Kind kind, const char* key, int def) {
    const std::string name = key;
    check(std::string_view(e.tab) == tab, name + ": tab " + e.tab);
    check(e.kind == kind, name + ": kind");
    check(std::string_view(e.id) == key && std::string_view(e.key) == key, name + ": id and key");
    check(std::string_view(e.section) == "s", name + ": section");
    check(e.def == def, name + ": default " + std::to_string(e.def));
    check(!e.developer, name + ": for players");
}

// What the menu writes to an ini for each row after one step to the right (the menu key: after capturing F9).
std::map<std::string, std::string> changed_ini(const std::vector<Entry>& entries) {
    Hooks hooks;
    hooks.key_name = [](int vk) { return "key " + std::to_string(vk); };
    Menu menu(entries, hooks);
    menu.open();
    for (size_t i = 0; i < entries.size(); ++i) {
        menu.nav(entries[i].kind == Kind::Key ? Nav::Activate : Nav::Right);
        menu.capture(re::kVkF9);
        menu.nav(Nav::Down);
    }
    std::map<std::string, std::string> ini;
    menu.save({{}, [&](const char*, const char* key, const std::string& value) { ini[key] = value; }});
    return ini;
}

}  // namespace

RE_TEST(menu_standard_tabs) {
    check(joined({std::begin(kStandardTabs), std::end(kStandardTabs)}) ==
              " | Game | Picture | Sound | Controls | Saves | Cheats",
          "the six tabs in the order on screen");
}

RE_TEST(menu_standard_window_rows) {
    const std::vector<Entry> rows = window_entries("s", false);
    check(rows.size() == 3, "window, integer_scale, borders");
    if (rows.size() != 3) return;
    row(rows[0], kTabPicture, Kind::Choice, "window", 1);
    row(rows[1], kTabPicture, Kind::Toggle, "integer_scale", 0);
    row(rows[2], kTabPicture, Kind::Choice, "borders", 0);
    check(rows[0].max == 1, "no exclusive full screen");
    check(window_entries("s", true)[0].max == 2, "with the exclusive full screen");
    check(std::string_view(rows[0].names[rows[0].def]) == "borderless", "the window default");
    check(std::string_view(rows[2].names[rows[2].def]) == "blur", "the borders default");
    const std::map<std::string, std::string> ini = changed_ini(rows);
    check(
        ini == std::map<std::string, std::string>{{"window", "windowed"}, {"integer_scale", "1"}, {"borders", "black"}},
        "the words of the ini");
}

RE_TEST(menu_standard_zoom) {
    const Entry zoom = zoom_entry("s");
    row(zoom, kTabPicture, Kind::Choice, "zoom", 0);
    check(zoom.max == 4, "Automatic and four fixed factors");

    std::string stored = "unsupported";
    int applied = -1;
    Hooks hooks;
    hooks.changed = [&](const char* id, int value) {
        check(std::string_view(id) == "zoom", "the zoom change uses the shared key");
        applied = value;
    };
    const Store store = {[&](const char*, const char*) -> std::optional<std::string> { return stored; },
                         [&](const char*, const char*, const std::string& value) { stored = value; }};
    Menu menu({zoom}, hooks);
    menu.load(store);
    check(menu.value("zoom") == 0 && re::settings::zoom_factor(stored) == 0, "unknown choice uses Automatic");
    menu.open();
    for (int factor = 1; factor <= 4; ++factor) {
        menu.nav(Nav::Right);
        check(applied == factor, "each choice is applied immediately");
        menu.save(store);
        check(stored == std::to_string(factor) + "x" && re::settings::zoom_factor(stored) == factor,
              "menu and engine use the same stored choice");
    }
    menu.nav(Nav::Right);
    menu.save(store);
    check(applied == 0 && stored == "auto", "cycling back immediately restores Automatic");
}

RE_TEST(menu_standard_volume_rows) {
    const std::vector<Entry> rows = volume_entries("s", {"master", "music", "sfx", "voice"});
    check(rows.size() == 4, "one row per channel");
    if (rows.size() != 4) return;
    const char* const keys[] = {"master_volume", "music_volume", "sfx_volume", "voice_volume"};
    for (size_t i = 0; i < rows.size(); ++i) {
        row(rows[i], kTabSound, Kind::Number, keys[i], 100);
        check(rows[i].min == 0 && rows[i].max == 100 && rows[i].step == 5, std::string(keys[i]) + ": 0 to 100 by 5");
    }
    const std::vector<Entry> two = volume_entries("s", {"sfx", "music"});
    check(two.size() == 2 && std::string_view(two[0].key) == "sfx_volume", "the order of the game");
    bool thrown = false;
    try {
        volume_entries("s", {"effects"});
    } catch (const std::logic_error&) {
        thrown = true;
    }
    check(thrown, "an unknown channel is refused");
}

RE_TEST(menu_standard_single_rows) {
    const Entry intro = skip_intro_entry("s");
    row(intro, kTabGame, Kind::Toggle, "skip_intro", 1);
    const Entry key = menu_key_entry("s");
    row(key, kTabControls, Kind::Key, "menu_key", re::kVkF10);
    check(changed_ini({key})["menu_key"] == "key " + std::to_string(re::kVkF9), "the menu key is stored by name");
}

RE_TEST(menu_standard_shares_a_tab_with_the_performance_rows) {
    std::vector<Entry> entries = window_entries("s", false);
    for (const Entry& e : re::perf::menu_entries(kTabPicture, "s")) entries.push_back(e);
    Menu menu(entries, {});
    check(menu.tabs() == std::vector<std::string>{"Picture"}, "one tab:" + joined(menu.tabs()));
    menu.open();
    check(menu.rows().size() == 5, "all rows on it");
}

RE_TEST(menu_standard_accepts_the_standard) {
    std::vector<Entry> entries = {skip_intro_entry("s")};
    for (const Entry& e : window_entries("s", true)) entries.push_back(e);
    for (const Entry& e : volume_entries("s", {"master", "music", "sfx", "voice"})) entries.push_back(e);
    entries.push_back(menu_key_entry("s"));
    entries.push_back({"quick_save", kTabSaves, Kind::Action});
    entries.push_back({"god_mode", kTabCheats, Kind::Toggle});
    check(problems(entries).empty(), "the standard menu:" + joined(problems(entries)));
    check(standard_problems(nullptr, 0).empty(), "an empty menu");
}

RE_TEST(menu_standard_problems_of_tabs) {
    one({{"a", "Graphics", Kind::Toggle}, {"b", "Graphics", Kind::Toggle}}, "Graphics");
    one({{"a", "game", Kind::Toggle}}, "game");  // the tab is a label key, the case counts
    one({{"a", kTabSound, Kind::Toggle}, {"b", kTabPicture, Kind::Toggle}}, "Picture");
    // Rows of one tab may be apart: only where a tab first appears counts.
    check(problems({{"a", kTabGame, Kind::Toggle}, {"b", kTabSound, Kind::Toggle}, {"c", kTabGame, Kind::Toggle}})
              .empty(),
          "the second row of the first tab");
    check(problems({{"a", "Teleporter", Kind::Action, nullptr, nullptr, 0, 0, 1, 1, nullptr, true}}).empty(),
          "a developer tab has any name");
    check(problems({{"a", kTabCheats, Kind::Toggle},
                    {"volume_music", kTabGame, Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true}})
              .empty(),
          "a developer row is not looked at");
}

RE_TEST(menu_standard_problems_of_old_spellings) {
    // Without section and key: the game stores the value itself.
    one({{"volume_music", kTabSound, Kind::Number}}, "music_volume");
    one({{"sharp", kTabPicture, Kind::Toggle, "s", "IntegerScale"}}, "integer_scale");
    one({{"VSync", kTabPicture, Kind::Toggle, "s", "VSync"}}, "vsync");  // id and key alike: one finding
    check(problems({{"window_mode", kTabPicture, Kind::Choice, "s", "Fullscreen"}}).size() == 2, "both spellings");
    check(problems({{"volume_music", kTabSound, Kind::Number}}, {"volume_music"}).empty(), "kept by its id");
    check(problems({{"music", kTabSound, Kind::Number, "s", "Music Volume"}}, {"Music Volume"}).empty(),
          "kept by its key");
    // An own setting of the original keeps its spelling, not its tab.
    one({{"volume_music", "Audio", Kind::Number}}, "Audio", {"volume_music"});
}

RE_TEST(menu_standard_window_size) {
    std::map<std::string, std::string> ini{{"width", "1440"}, {"height", "900"}};
    const Store store{[&](const char*, const char* key) -> std::optional<std::string> {
                          const auto found = ini.find(key);
                          return found == ini.end() ? std::nullopt : std::optional<std::string>(found->second);
                      },
                      [&](const char*, const char* key, const std::string& value) { ini[key] = value; }};
    check(window_entries("s", false).size() == 3, "the size row is opt-in");
    Hooks hooks;
    re::WindowSize applied{};
    hooks.apply_window_size = [&](re::WindowSize size) {
        if (size.width > 1280) return false;
        applied = size;
        return true;
    };
    Menu menu({window_size_entry("s")}, hooks);
    menu.load(store);
    menu.open();
    check(menu.tabs() == std::vector<std::string>{"Picture"}, "window size is in Picture");
    check(menu.shown(*menu.rows().front()) == "1440 x 900", "show the launcher's exact custom size");
    menu.nav(Nav::Right);
    check(menu.shown(*menu.rows().front()) == "Automatic", "wrap from custom to Automatic");
    menu.nav(Nav::Right);
    check(applied.width == 1280 && applied.height == 720, "apply the 720p preset immediately");
    menu.nav(Nav::Right);
    menu.save(store);
    check(ini == std::map<std::string, std::string>{{"width", "1280"}, {"height", "720"}},
          "a rejected choice keeps the last applied size and the launcher keys");
    menu.set_window_size({});
    menu.save(store);
    check(ini == std::map<std::string, std::string>{{"width", "0"}, {"height", "0"}},
          "a native resize can persist Automatic without applying another size");
}
