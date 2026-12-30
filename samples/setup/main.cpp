// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The setup of the invented game "Lantern Harbor": the template for a game's setup/main.cpp and the program that
// tests/test_setup_run.cpp drives. ferry.cpp shows the rarer fields. See docs/setup.md.
#include <windows.h>

#include <string>

#include "anvil_setup.h"
#include "re/file.h"
#include "re/ini.h"
#include "re/setup.h"

namespace {

using namespace re::setup;

GameCheck check(const std::string& game) {
    std::string data;
    if (!re::read_file(re::join_path(game, "lantern.dat"), &data))
        return {GameState::Missing, "No Lantern Harbor in this folder, lantern.dat is missing."};
    // A real game compares re::sha256_file with the versions it knows.
    if (data.find("Stands for the data") != 0)
        return {GameState::Unknown, "Lantern Harbor found, but this version is unknown."};
    return {GameState::Known, "Found Lantern Harbor. Ready to install."};
}

// What only this game needs: the name of the player from "/player <name>".
bool write_player(const Places& places, const Choice& choice, const Progress&, std::string* error) {
    const auto name = choice.extra.find("/player");
    if (name == choice.extra.end()) return true;
    const std::string path = re::join_path(places.install_dir, "lantern.ini");
    re::IniFile ini;
    ini.load(path);
    if (ini.set("game", "player", name->second) && ini.save(path)) return true;
    *error = "Could not write " + path + ".";
    return false;
}

Spec lantern() {
    Spec spec = packed_spec();
    spec.display_name = "Lantern Harbor";
    spec.publisher = "anvil";
    spec.background_env = "LANTERN_BACKGROUND";
    spec.menu_folder = "Lantern Harbor";
    spec.game_value = "LanternDir";
    spec.links = {{"Lantern Harbor", spec.launcher, "", false}, {"Lantern Harbor", spec.launcher, "", true}};
    spec.remember = {{"lantern.ini", "game", "folder", false, false}};
    spec.extra_switches = {"/player"};
    spec.texts.intro =
        "This is a new engine for Lantern Harbor. It needs your own installed copy of the game and does not change it.";
    spec.texts.game_label = "Game folder (the one with lantern.dat):";
    spec.texts.browse_title = "Choose the folder of Lantern Harbor";
    spec.texts.kept = "Your settings (lantern.ini) are kept.";
    spec.check = check;
    spec.after_install = write_player;
    return spec;
}

}  // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    return run(instance, lantern());
}
