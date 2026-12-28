// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#pragma once
#include <cstddef>
#include <cstdint>

namespace re::detail {

// Bytes of the ID3v2 tag at the start of data with header and footer, at most size. 0: there is none.
size_t id3v2_size(const uint8_t* data, size_t size);

}  // namespace re::detail
