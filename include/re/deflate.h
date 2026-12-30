// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Writing zlib streams without zlib. re/inflate.h reads them.
#pragma once
#include <cstdint>
#include <vector>

#include "re/bytes.h"

namespace re {

// A complete zlib stream: header, one deflate block with the fixed Huffman codes and the Adler-32. It packs less well
// than zlib, and every inflate reads it. max_chain limits how many earlier places are tried per byte (time against
// size). The input is at most 2 GiB.
//
// The output bytes are part of the contract: games write files in an original's format with it and compare bytes. A
// change of the compressor keeps them or is a new function.
std::vector<uint8_t> zlib_compress(ByteView in, int max_chain = 24);

}  // namespace re
