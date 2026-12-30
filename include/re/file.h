// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Files and folders. Every path is UTF-8 (wide Win32 functions on Windows, so folder names outside the ANSI code page
// work). A game that has ANSI paths converts at its own border with from_ansi. Nothing above Windows XP.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace re {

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
bool write_file(const std::string& path, const std::vector<uint8_t>& data);
bool make_dirs(const std::string& dir);
// Names (not paths) of the files or the folders in dir, sorted without regard to case.
std::vector<std::string> list_dir(const std::string& dir, bool folders);
// dir/relative ('/' separated) as it is spelled on disk, "" if missing. Finds "data/file" for "Data/FILE" on Linux.
std::string find_nocase(const std::string& dir, const std::string& relative);
// First of files (relative to dir) that is missing or empty, "" if all are there.
std::string missing_file(const std::string& dir, const std::vector<std::string>& files);

std::string executable_dir();

// The system ANSI code page (Windows; elsewhere both pass through). false: a character does not exist there, so an
// engine that opens files with ANSI functions cannot use the text.
bool to_ansi(const std::string& utf8, std::string* out);
std::string from_ansi(const std::string& bytes);

}  // namespace re
