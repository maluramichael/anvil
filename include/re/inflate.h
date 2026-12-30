// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Deflate (RFC 1951) and the zlib frame (RFC 1950) without zlib, and the two checksums that go with them.
//
// max_size is the limit for the output: more than max_size bytes is damage, 0 means no limit. Pass it for untrusted
// data whose size is known, a small stream can unpack to a thousand times its length.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "re/bytes.h"

namespace re {

// expected_size only reserves the output buffer. Damaged input or more than max_size bytes throws std::runtime_error.
std::vector<uint8_t> inflate_raw(ByteView in, size_t expected_size = 0, size_t max_size = 0);
// Two header bytes, the deflate stream and its Adler-32, which must be there and match. Bytes after it are ignored.
std::vector<uint8_t> zlib_decompress(ByteView in, size_t expected_size = 0, size_t max_size = 0);

// The same without exceptions: false on damaged input, above max_size or out of memory, then *out is empty. *out keeps
// its capacity, so one buffer serves many calls.
bool try_inflate_raw(ByteView in, size_t max_size, std::vector<uint8_t>* out);
bool try_zlib_decompress(ByteView in, size_t max_size, std::vector<uint8_t>* out);

// CRC-32 (polynomial 0xEDB88320, as in ZIP, PNG and zlib). Pass the last result to go on with the next piece.
uint32_t crc32(const void* data, size_t size, uint32_t crc = 0);
// Adler-32 (RFC 1950). Pass the last result to go on with the next piece.
uint32_t adler32(const void* data, size_t size, uint32_t adler = 1);

}  // namespace re
