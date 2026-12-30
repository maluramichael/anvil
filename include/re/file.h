// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Files and folders. Every path is UTF-8 (wide Win32 functions on Windows, so folder names outside the ANSI code page
// work). A game that has ANSI paths converts at its own border with from_ansi. Nothing above Windows XP.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "re/bytes.h"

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
// The whole file; throws std::runtime_error naming the path where read_file returns false.
std::vector<uint8_t> load_file(const std::string& path);
bool remove_file(const std::string& path);  // true also if it was not there
bool remove_dir(const std::string& path);   // only an empty folder; false if it was not there
// Copies a file; the folder of to has to exist. false with overwrite == false if to is there. Windows keeps the
// attributes of from, so the copy of a read-only file is read-only.
bool copy_file(const std::string& from, const std::string& to, bool overwrite);
bool replace_file(const std::string& from, const std::string& to);  // renames from over an existing to, write-through
// A path as a game's files write it, ready to open. Windows: unchanged. Elsewhere backslashes become slashes, "//"
// collapses and each part is spelled as on disk (re::ci_path); a trailing slash, "." and ".." stay where they are.
std::string native_path(const std::string& path);
// Names (not paths) of the files or the folders in dir, sorted without regard to case.
std::vector<std::string> list_dir(const std::string& dir, bool folders);
// dir/relative ('/' separated) as it is spelled on disk, "" if missing. Finds "data/file" for "Data/FILE" on Linux.
std::string find_nocase(const std::string& dir, const std::string& relative);
// First of files (relative to dir) that is missing or empty, "" if all are there.
std::string missing_file(const std::string& dir, const std::vector<std::string>& files);

std::string executable_dir();
// The folder a game keeps its data in. Inside a macOS app (exe_dir ends in ".app/Contents/MacOS") that is the folder
// beside the app if marker_file (relative to it) is there, else <home>/Games/<app_name>; else exe_dir itself.
std::string program_dir_for(const std::string& exe_dir, const std::string& home, const std::string& app_name,
                            const std::string& marker_file);
// program_dir_for with executable_dir() and $HOME.
std::string program_dir(const std::string& app_name, const std::string& marker_file);

// The system ANSI code page (Windows; elsewhere both pass through). false: a character does not exist there, so an
// engine that opens files with ANSI functions cannot use the text.
bool to_ansi(const std::string& utf8, std::string* out);
std::string from_ansi(const std::string& bytes);

// A file mapped read only: the system loads the pages that are touched, for films and large archives. An empty file
// gives an empty view. Elsewhere than on Windows the path goes through native_path.
class MappedFile {
public:
    explicit MappedFile(const std::string& utf8_path);  // throws std::runtime_error naming the path
    ~MappedFile();
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    ByteView view() const { return {data_, size_}; }
    const std::string& path() const { return path_; }

private:
    std::string path_;
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
};

// Reads at any position, for archives that together do not fit into the address space of a 32 bit process. Paths as
// with MappedFile. Not thread safe.
class RandomAccessFile {
public:
    explicit RandomAccessFile(const std::string& utf8_path);  // throws std::runtime_error naming the path
    ~RandomAccessFile();
    RandomAccessFile(const RandomAccessFile&) = delete;
    RandomAccessFile& operator=(const RandomAccessFile&) = delete;

    uint64_t size() const { return size_; }  // as it was when the file was opened
    const std::string& path() const { return path_; }

    // Exactly size bytes from offset; throws std::runtime_error if that would pass the end or reading fails.
    void read_at(uint64_t offset, void* out, size_t size) const;
    std::vector<uint8_t> read_at(uint64_t offset, size_t size) const;
    // At most size bytes, shorter (or empty) at the end of the file.
    std::vector<uint8_t> read_up_to(uint64_t offset, size_t size) const;

private:
    std::string path_;
#ifdef _WIN32
    void* handle_ = nullptr;
#else
    int fd_ = -1;
#endif
    uint64_t size_ = 0;
};

}  // namespace re
