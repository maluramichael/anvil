// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The operating system as the launcher core needs it: files, processes, the registry, the game stores. Every path is
// UTF-8 (wide Win32 functions on Windows, so folder names outside the ANSI code page work). No window header here, and
// nothing above Windows XP.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "re/file.h"
#include "re/strings.h"
#include "re/user_dir.h"

namespace re::launcher {

using re::iequals;
using re::lower;
using re::trim;

using re::dir_exists;
using re::file_exists;
using re::file_name;
using re::file_size;
using re::find_nocase;
using re::join_path;
using re::list_dir;
using re::make_dirs;
using re::missing_file;
using re::parent_dir;
using re::read_file;
using re::read_range;
using re::write_file;

using re::executable_dir;

// The arguments of the process in UTF-8, without the program name.
std::vector<std::string> process_arguments(int argc, char** argv);
std::string env_value(const std::string& name);
void set_env(const std::string& name, const std::string& value);  // inherited by started programs
using re::user_dir;                                               // for settings if the program folder is read-only
std::string system_language();                                    // "de", "en", ...

using re::from_ansi;
using re::to_ansi;

struct Run {
    std::string exe;
    std::vector<std::string> args;
    std::string dir;              // working folder, empty: the current one
    bool wait = false;            // wait for the end and report the exit code
    bool capture = false;         // collect stdout and stderr (implies wait)
    bool inherit_output = false;  // hand down the own stdout and stderr (unattended runs)
    int timeout_ms = 0;           // with wait: kill after this time, 0: no limit
    bool watch = false;           // without wait: RunResult::ended tells later whether the program still runs
};

struct RunResult {
    bool started = false;
    bool timed_out = false;
    int exit_code = -1;
    std::string error;  // why it did not start, from the system
    std::string output;
    // With watch: nothing while the program runs, then its exit code (-1 after a signal). Returns at once and never
    // ends the program, letting go of it does not either.
    std::function<std::optional<int>()> ended{};
};

RunResult run(const Run& r);
// Opens a folder, file or web address with the program the system has for it.
bool open_path(const std::string& path_or_url);

// Game stores. Each returns "" when it has nothing (always on systems without that store).
std::string registry_value(bool machine, const std::string& key, const std::string& name);  // both registry views
std::string gog_path(const std::string& product_id);
std::string setup_entry(const std::string& app, const std::string& value);  // uninstall entry of the own setup
std::vector<std::string> steam_libraries();
std::string steam_game(const std::string& folder_name);  // <library>/steamapps/common/<folder_name>
// The "path" lines of Steam's libraryfolders.vdf.
std::vector<std::string> parse_steam_libraries(const std::string& vdf);

}  // namespace re::launcher
