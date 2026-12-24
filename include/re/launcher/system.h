// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The operating system as the launcher core needs it: files, processes, the registry, the game stores. Every path is
// UTF-8 (wide Win32 functions on Windows, so folder names outside the ANSI code page work). No window header here, and
// nothing above Windows XP.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace re {
namespace launcher {

std::string trim(const std::string& s);
std::string lower(std::string s);  // ASCII only
bool iequals(const std::string& a, const std::string& b);

std::string join_path(const std::string& dir, const std::string& name);
std::string parent_dir(const std::string& path);  // "" for a bare name
std::string file_name(const std::string& path);

bool file_exists(const std::string& path);
bool dir_exists(const std::string& path);
uint64_t file_size(const std::string& path);  // 0 if missing
bool read_file(const std::string& path, std::string* out);
bool read_range(const std::string& path, uint64_t offset, size_t size, std::string* out);  // exactly size bytes
// Writes a temporary file beside the target and renames it over, creating the folders on the way.
bool write_file(const std::string& path, const std::string& data);
bool make_dirs(const std::string& dir);
// Names (not paths) of the files or the folders in dir, sorted without regard to case.
std::vector<std::string> list_dir(const std::string& dir, bool folders);
// dir/relative ('/' separated) as it is spelled on disk, "" if missing. Finds "data/file" for "Data/FILE" on Linux.
std::string find_nocase(const std::string& dir, const std::string& relative);
// First of files (relative to dir) that is missing or empty, "" if all are there.
std::string missing_file(const std::string& dir, const std::vector<std::string>& files);

std::string executable_dir();
// The arguments of the process in UTF-8, without the program name.
std::vector<std::string> process_arguments(int argc, char** argv);
std::string env_value(const std::string& name);
void set_env(const std::string& name, const std::string& value);  // inherited by started programs
// %APPDATA%\app, ~/Library/Application Support/app or ~/.config/app: for settings if the program folder is read-only.
std::string user_dir(const std::string& app);
std::string system_language();  // "de", "en", ...

// The system ANSI code page (Windows; elsewhere both pass through). false: a character does not exist there, so an
// engine that opens files with ANSI functions cannot use the text.
bool to_ansi(const std::string& utf8, std::string* out);
std::string from_ansi(const std::string& bytes);

struct Run {
    std::string exe;
    std::vector<std::string> args;
    std::string dir;              // working folder, empty: the current one
    bool wait = false;            // wait for the end and report the exit code
    bool capture = false;         // collect stdout and stderr (implies wait)
    bool inherit_output = false;  // hand down the own stdout and stderr (unattended runs)
    int timeout_ms = 0;           // with wait: kill after this time, 0: no limit
};

struct RunResult {
    bool started = false;
    bool timed_out = false;
    int exit_code = -1;
    std::string error;  // why it did not start, from the system
    std::string output;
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

}  // namespace launcher
}  // namespace re
