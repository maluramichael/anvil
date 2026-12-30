// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// ZIP reader after the PKWARE APPNOTE with re/inflate.h. Stored and deflated entries, names in UTF-8 or
// code page 437. No ZIP64, no encryption, no split archives.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace re::launcher {

struct ZipEntry {
    std::string name;  // UTF-8, '/' separated
    uint16_t method = 0, flags = 0;
    uint32_t crc = 0, packed_size = 0, size = 0, local_offset = 0;
    bool directory = false;
    bool symlink = false;  // never unpacked
};

class Zip {
public:
    // Reads the directory. false with *error if the file is no usable ZIP.
    bool open(const std::string& path, std::string* error);
    const std::vector<ZipEntry>& entries() const { return entries_; }
    // Unpacks one entry (at most 512 MB) and checks size and CRC-32.
    bool read(const ZipEntry& e, std::string* out, std::string* error) const;

private:
    std::string path_;
    uint64_t size_ = 0;
    std::vector<ZipEntry> entries_;
};

// Cleans an entry name for unpacking. false for absolute paths, "..", ':', control characters, device names (CON, NUL,
// ...) and parts that end in a dot or space.
bool safe_zip_path(const std::string& name, std::string* clean);

// re/inflate.h for strings: false unless exactly out_size bytes came out.
bool inflate_raw(const uint8_t* in, size_t in_size, size_t out_size, std::string* out);
uint32_t crc32(const std::string& data);

}  // namespace re::launcher
