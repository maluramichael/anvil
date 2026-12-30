// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Private to anvil: the parts of the installer. The texts are in paths.cpp, the command line in options.cpp, what asks
// Windows in install_win32.cpp, the window in run_win32.cpp.
#pragma once
#include <string>
#include <vector>

#include "re/setup.h"

namespace re::setup::detail {

inline constexpr char kTestKey[] = "Software\\anvil-setup-test";

// One spelling for a folder: with '/' the installed copy would not recognise its own path.
std::string clean_folder(std::string path);
std::string link_arguments(const Link& link, const std::string& game);
std::string uninstall_command(const std::string& uninstaller, const Places& places, bool silent);
std::string test_menu_dir(const std::string& test_root);

// What run() is asked to do. Every switch may start with '/' or '-', in any upper and lower case.
struct Options {
    bool silent = false, uninstall = false;
    bool background = false, quit = false;  // a test of the window, also set by a shot
    std::string dir, test_root, shot;
    Choice choice;
    std::string without_value;  // a switch that lacks its value: "/testroot" alone must not mean the real profile
    std::vector<std::string> ignored;  // unknown ones
};
Options parse_options(const std::vector<std::string>& args, const std::vector<std::string>& extra_switches);

enum ExitCode { kDone = 0, kFailed = 1, kUnknownVersion = 2, kNoGame = 3 };

// Spec::check for a full path, Missing for everything else.
GameCheck check_game(const Spec& spec, const std::string& game);
// The folder of the last time, else the first likely one with a game in it, else the folder of the last time as it is.
std::string find_game(const Spec& spec, const std::string& last);

// "" where Windows names no folder. Outside Windows all are empty.
struct UserFolders {
    std::string local_data, programs_menu, desktop;
};
UserFolders user_folders();
std::string registry_text(const std::string& key, const std::string& name);  // of the user, "" if missing

// Windows only from here on.
std::string running_exe();
bool same_file(const std::string& a, const std::string& b);  // also for folders; false if one is missing
bool make_writable(const std::string& path);                 // takes the read-only attribute away
bool can_replace(const std::string& path);                   // makes it writable; false for a running program

struct Shortcut {
    std::string path, target, arguments, working_dir, icon, description;
};
bool make_shortcut(const Shortcut& shortcut);

bool write_apps_entry(const Spec& spec, const Places& places, const std::string& game);
bool remove_apps_entry(const Places& places);

}  // namespace re::setup::detail
