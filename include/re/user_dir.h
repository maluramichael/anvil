// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Where a program puts its files when its own folder cannot be written (installed under Program Files, a read-only
// medium). The launcher and the game pass the same id, so both mean the same folder. Every path is UTF-8.
//
//   const std::string dir = re::data_dir("mygame", re::executable_dir());                  // write the log here
//   const std::string ini = re::data_file("mygame", re::executable_dir(), "mygame.ini");  // read the settings there
//
// Only for files that would lie beside the program and cannot: settings, the log, saves of a game that writes them
// beside the program. Saves that already have a place in a user folder stay there, whatever folder that is: such a game
// passes that folder itself, nothing of the players is moved.
#pragma once
#include <string>

namespace re {

// %APPDATA%\app_id on Windows, ~/Library/Application Support/app_id on macOS, elsewhere $XDG_CONFIG_HOME/app_id or
// ~/.config/app_id. app_id is Info::id of the launcher. Creates nothing.
std::string user_dir(const std::string& app_id);

// Creates and removes a small file with a unique name; false for a missing folder.
bool dir_writable(const std::string& dir_utf8);

// program_dir if it can be written, else user_folder.
std::string choose_data_dir(const std::string& program_dir, const std::string& user_folder, bool program_dir_writable);

// The folder to write to: program_dir or, if that cannot be written, user_dir(app_id), which is created then.
std::string data_dir(const std::string& app_id, const std::string& program_dir);

// The file to read: the one in user_dir(app_id) if it exists there, else the one in program_dir (also if it is
// missing). A file in the user folder keeps winning when program_dir can be written again: who changes a file writes it
// back to where it was read and takes data_dir only when that fails or the file is new.
std::string data_file(const std::string& app_id, const std::string& program_dir, const std::string& name);

}  // namespace re
