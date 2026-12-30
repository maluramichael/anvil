// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// MappedFile and RandomAccessFile of re/file.h on macOS and Linux. Windows: file_map_win32.cpp.
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>

#include "re/file.h"

namespace re {
namespace {

// Opens for reading and asks for the size; throws with the path. A folder is not a file.
int open_for_reading(const std::string& path, uint64_t* size) {
    const int fd = open(native_path(path).c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) throw std::runtime_error("cannot read file: " + path);
    struct stat st = {};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        throw std::runtime_error("cannot read file: " + path);
    }
    *size = static_cast<uint64_t>(st.st_size);
    return fd;
}

}  // namespace

MappedFile::MappedFile(const std::string& utf8_path) : path_(utf8_path) {
    uint64_t size = 0;
    const int fd = open_for_reading(path_, &size);
    void* view = MAP_FAILED;
    if (size > 0 && size <= SIZE_MAX) view = mmap(nullptr, static_cast<size_t>(size), PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);  // the mapping stays without the descriptor
    if (size == 0) return;
    if (view == MAP_FAILED) throw std::runtime_error("cannot map file: " + path_);
    data_ = static_cast<const uint8_t*>(view);
    size_ = static_cast<size_t>(size);
}

MappedFile::~MappedFile() {
    if (data_) munmap(const_cast<uint8_t*>(data_), size_);
}

RandomAccessFile::RandomAccessFile(const std::string& utf8_path) : path_(utf8_path) {
    fd_ = open_for_reading(path_, &size_);
}

RandomAccessFile::~RandomAccessFile() {
    close(fd_);
}

void RandomAccessFile::read_at(uint64_t offset, void* out, size_t size) const {
    if (offset > size_ || size > size_ - offset) throw std::runtime_error("read past the end of file: " + path_);
    uint8_t* to = static_cast<uint8_t*>(out);
    while (size > 0) {
        const ssize_t got = pread(fd_, to, size, static_cast<off_t>(offset));
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) throw std::runtime_error("cannot read file: " + path_);
        to += got;
        offset += static_cast<uint64_t>(got);
        size -= static_cast<size_t>(got);
    }
}

}  // namespace re
