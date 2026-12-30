// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Private to anvil: the parts of the installer. The texts are in paths.cpp, what asks Windows in install_win32.cpp.
#pragma once
#include <string>

#include "re/setup.h"

namespace re::setup::detail {

inline constexpr char kTestKey[] = "Software\\anvil-setup-test";

std::string link_arguments(const Link& link, const std::string& game);
std::string uninstall_command(const std::string& uninstaller, const Places& places, bool silent);
std::string test_menu_dir(const std::string& test_root);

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
