// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The installer of a game without its window: a Spec says what is installed, install() and uninstall() do it for the
// signed-in user, without administrator rights. Every string is UTF-8, every path has backslashes. full_path and
// places_for run on every system, the rest on Windows only (XP and up).
// Names are data: what players have in their registry and folders since an earlier release goes into the Spec as it is.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace re::setup {

struct File {
    int id = 0;        // of the resource in the exe
    std::string name;  // of the installed file, directly in the install folder
};

struct Link {
    std::string name;       // without ".lnk"
    std::string target;     // name of an installed file
    std::string arguments;  // "{game}" becomes the quoted game folder
    bool desktop = false;   // on the desktop, only when the player wants it; else in the Start menu
};

// Writes the game folder into an ini file of the install folder. Everything else in the file stays.
struct Remember {
    std::string file, section, key;
    bool only_if_missing = false;  // a value that is there stays
    bool utf16 = false;            // for a program that reads with the profile functions of Windows; else UTF-8
};

enum class GameState { Missing, Known, Unknown };  // Unknown: a game, but no version we know

struct GameCheck {
    GameState state = GameState::Missing;
    std::string text;
};

struct Places {
    std::string install_dir, menu_dir, desktop_dir;
    std::string apps_key;   // the whole key below HKEY_CURRENT_USER
    std::string test_root;  // "" for a real installation
};

struct Choice {
    std::string game;
    bool desktop = false, force = false;
    std::map<std::string, std::string> extra;  // switch ("/movies") to value
};

struct Blob {
    const void* data = nullptr;
    size_t size = 0;
};
using Payload = std::function<Blob(int id)>;  // the resources of the exe

struct Progress {
    std::function<void(uint64_t done, uint64_t total, const std::string& what)> report;
    std::function<bool()> cancelled;
};

struct Texts {
    std::string intro, game_label, browse_title, kept;
};

struct Spec {
    std::string name;  // install folder, Apps key, log
    std::string display_name, publisher, version, background_env;
    std::string engine, launcher, icon_file;  // names of installed files; no icon_file: the icon of the launcher
    std::string uninstaller;                  // name of the installed copy of the setup
    std::string menu_folder;                  // "" puts the links directly into Programs
    std::string game_value;                   // value of the Apps entry that holds the game folder, "" for none
    bool silent_uses_likely = false;          // a silent run without a game folder takes the first likely one
    std::vector<File> files;
    std::vector<Link> links;
    std::vector<Remember> remember;
    std::vector<std::string> remove;          // files made at run time that uninstall deletes
    std::vector<std::string> extra_switches;  // each takes one value
    Texts texts;
    std::function<GameCheck(const std::string& game)> check;
    std::function<std::vector<std::string>()> likely_folders;
    std::function<bool(const Places&, const Choice&, const Progress&, std::string* error)> after_install;
    std::function<void(const Places&)> after_uninstall;
};

// A drive or network path without relative parts, by the rules of Windows on every system.
bool full_path(const std::string& path);

// Where everything goes. An empty dir means the folder of the last installation, else the default one. With a test_root
// all folders lie below it and the registry key is one of its own; a dir outside of it is ignored.
Places places_for(const Spec& spec, const std::string& dir, const std::string& test_root);

// Installs or updates. A program that still runs is noticed before anything is replaced.
bool install(const Spec& spec, const Places& places, const Choice& choice, const Payload& payload, std::string* error);

// Deletes the files, links and registry entries that the Spec names and the folder if it is empty then.
// *own_copy_left: the running program is the installed copy, call remove_own_copy() as the last thing before the end.
bool uninstall(const Spec& spec, const Places& places, bool* own_copy_left, std::string* error);

// Has the running program deleted after its end, then its folder if it is empty. Does nothing if the program runs from
// elsewhere. Call it after the last message box: it tries for about ten minutes only.
void remove_own_copy(const Places& places);

}  // namespace re::setup
