// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The setup of the invented game "Tin Ferry" shows what main.cpp does not need: the game is one file, the player
// chooses a language, and the setup copies the game in a long step with a progress bar and Cancel.
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <string>

#include "anvil_setup.h"
#include "re/clock.h"
#include "re/file.h"
#include "re/setup.h"

namespace {

using namespace re::setup;

constexpr size_t kParts = 10;
const char* const kCopies[] = {"ferry.rom", "language.txt"};

GameCheck check(const std::string& game) {
    std::string data;
    if (!re::read_file(game, &data)) return {GameState::Missing, "Choose your Tin Ferry ROM file."};
    if (data.find("TIN FERRY") != 0) return {GameState::Unknown, "This is not a known ROM of Tin Ferry."};
    return {GameState::Known, "Found Tin Ferry. Install copies it."};
}

// Block by block, to report the progress and to look for Cancel. "/pause <ms>" after each block is for the tests.
bool copy_game(const Places& places, const Choice& choice, const Progress& progress, std::string* error) {
    const auto pause = choice.extra.find("/pause");
    const unsigned wait_ms = pause == choice.extra.end() ? 0 : std::strtoul(pause->second.c_str(), nullptr, 10);
    std::string data, copy;
    if (!re::read_file(choice.game, &data)) {
        *error = "Could not read " + choice.game + ".";
        return false;
    }
    const size_t block = data.size() / kParts + 1;
    for (size_t part = 0; part < kParts; ++part) {
        if (progress.cancelled()) return false;
        copy += data.substr(std::min(part * block, data.size()), block);
        if (!re::write_file(re::join_path(places.install_dir, "ferry.rom"), copy)) {
            *error = "Could not write the copy of the game.";
            return false;
        }
        progress.report(part + 1, kParts, "Copying the game");
        re::sleep_ms(wait_ms);
    }
    if (data.find("THE END") == std::string::npos) {
        *error = "The ROM is damaged, its end is missing.";
        return false;
    }
    return re::write_file(re::join_path(places.install_dir, "language.txt"), choice.extra.at("/lang"));
}

void remove_game(const Places& places) {
    for (const char* name : kCopies) re::remove_file(re::join_path(places.install_dir, name));
}

bool holds_original(const std::string& target, std::string* reason) {
    if (!re::file_exists(re::join_path(target, "tinferry.exe"))) return false;
    *reason = "This folder holds the original Tin Ferry. Choose another one.";
    return true;
}

Spec ferry() {
    Spec spec = packed_spec();
    spec.display_name = "Tin Ferry";
    spec.publisher = "anvil";
    spec.background_env = "FERRY_BACKGROUND";
    spec.menu_folder = "Tin Ferry";
    spec.game_value = "RomPath";
    spec.links = {{"Tin Ferry", spec.launcher, "", false}, {"Tin Ferry", spec.launcher, "", true}};
    spec.game_is_file = true;
    spec.game_file_filter = "ROM files|*.rom;*.bin|All files|*.*";
    spec.game_switch = "/rom";
    spec.options = {{"/lang", "Language:", {{"english", "English"}, {"german", "Deutsch"}}, "english"}};
    spec.extra_switches = {"/pause"};
    spec.long_step = true;
    spec.texts.intro = "This is a new engine for Tin Ferry. It needs your own ROM of the game and copies it.";
    spec.texts.game_label = "ROM file:";
    spec.texts.browse_title = "Choose your ROM of Tin Ferry";
    spec.check = check;
    spec.after_install = copy_game;
    spec.after_uninstall = remove_game;
    spec.refuse_target = holds_original;
    return spec;
}

}  // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    return run(instance, ferry());
}
