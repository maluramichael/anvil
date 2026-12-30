// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// MappedFile and RandomAccessFile of re/file.h on Win32 (XP and up). The other systems: file_map_posix.cpp.
#include <windows.h>

#include <stdexcept>

#include "re/file.h"
#include "win_text.h"

namespace re {
namespace {

// Opens for reading and asks for the size; throws with the path.
HANDLE open_for_reading(const std::string& path, DWORD flags, uint64_t* size) {
    const HANDLE file = CreateFileW(detail::widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL | flags, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot read file: " + path);
    LARGE_INTEGER n = {};
    if (!GetFileSizeEx(file, &n)) {
        CloseHandle(file);
        throw std::runtime_error("cannot read the size of file: " + path);
    }
    *size = static_cast<uint64_t>(n.QuadPart);
    return file;
}

}  // namespace

MappedFile::MappedFile(const std::string& utf8_path) : path_(utf8_path) {
    uint64_t size = 0;
    const HANDLE file = open_for_reading(path_, 0, &size);
    void* view = nullptr;
    if (size > 0 && size <= SIZE_MAX) {
        const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (mapping) {
            view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
            CloseHandle(mapping);  // the view keeps the mapping and the file open
        }
    }
    CloseHandle(file);
    if (size > 0 && !view) throw std::runtime_error("cannot map file: " + path_);
    data_ = static_cast<const uint8_t*>(view);
    size_ = static_cast<size_t>(size);
}

MappedFile::~MappedFile() {
    if (data_) UnmapViewOfFile(data_);
}

RandomAccessFile::RandomAccessFile(const std::string& utf8_path) : path_(utf8_path) {
    handle_ = open_for_reading(path_, FILE_FLAG_RANDOM_ACCESS, &size_);
}

RandomAccessFile::~RandomAccessFile() {
    CloseHandle(handle_);
}

void RandomAccessFile::read_at(uint64_t offset, void* out, size_t size) const {
    if (offset > size_ || size > size_ - offset) throw std::runtime_error("read past the end of file: " + path_);
    uint8_t* to = static_cast<uint8_t*>(out);
    while (size > 0) {
        // OVERLAPPED carries the position, no SetFilePointer needed (synchronous from XP on).
        OVERLAPPED at = {};
        at.Offset = static_cast<DWORD>(offset & 0xffffffffu);
        at.OffsetHigh = static_cast<DWORD>(offset >> 32);
        const DWORD want = size < 0x40000000u ? static_cast<DWORD>(size) : 0x40000000u;
        DWORD got = 0;
        if (!ReadFile(handle_, to, want, &got, &at) || got == 0) throw std::runtime_error("cannot read file: " + path_);
        to += got;
        offset += got;
        size -= got;
    }
}

}  // namespace re
