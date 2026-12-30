// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// SHA-256 (FIPS 180-4) of bytes or of a file, for the check of a game folder. The same code on every system, no codec
// or library of the system. Not streaming, no HMAC.
#pragma once
#include <cstddef>
#include <string>

namespace re {

std::string sha256_hex(const void* data, size_t size);  // 64 lower case hex digits
// "" if the file cannot be read. UTF-8 path, read in pieces, never the whole file at once.
std::string sha256_file(const std::string& utf8_path);

}  // namespace re
