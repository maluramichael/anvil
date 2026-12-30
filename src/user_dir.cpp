// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/user_dir.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include "re/clock.h"
#include "re/file.h"
#include "win_text.h"

namespace re {

std::string user_dir(const std::string& app_id) {
#ifdef _WIN32
    const std::string base = detail::env_value("APPDATA");
#elif defined(__APPLE__)
    const std::string base = join_path(detail::env_value("HOME"), "Library/Application Support");
#else
    std::string base = detail::env_value("XDG_CONFIG_HOME");
    if (base.empty()) base = join_path(detail::env_value("HOME"), ".config");
#endif
    return join_path(base, app_id);
}

bool dir_writable(const std::string& dir_utf8) {
    if (!dir_exists(dir_utf8)) return false;
    // Only a try tells: the attributes of a folder say nothing about access lists and read-only media.
    const std::string name = "write-test-" + std::to_string(process_id()) + "-" + std::to_string(high_res_counter());
    const std::string path = join_path(dir_utf8, name + ".tmp");
#ifdef _WIN32
    const HANDLE file = CreateFileW(detail::widen(path).c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    CloseHandle(file);
#else
    const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0) return false;
    close(file);
    unlink(path.c_str());
#endif
    return true;
}

std::string choose_data_dir(const std::string& program_dir, const std::string& user_folder, bool program_dir_writable) {
    return program_dir_writable ? program_dir : user_folder;
}

std::string data_dir(const std::string& app_id, const std::string& program_dir) {
    const bool writable = dir_writable(program_dir);
    const std::string dir = choose_data_dir(program_dir, user_dir(app_id), writable);
    if (!writable) make_dirs(dir);
    return dir;
}

std::string data_file(const std::string& app_id, const std::string& program_dir, const std::string& name) {
    const std::string user = join_path(user_dir(app_id), name);
    return file_exists(user) ? user : join_path(program_dir, name);
}

}  // namespace re
