// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Reading PNG pictures (W3C, Portable Network Graphics, second edition) without libpng or zlib.
//
// All colour types at 1 to 16 bits (16 bits are cut to 8), all five line filters, Adam7 and tRNS. Gamma, colour
// profiles and texts are passed over. A wrong chunk CRC and an unknown critical chunk are errors, and so is a picture
// with a side over 16384 or more than 64 * 1024 * 1024 pixels.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "re/bytes.h"

namespace re {

// Top row first, pixels 0xAARRGGBB, width * height of them.
struct Pixels {
    int width = 0, height = 0;
    std::vector<uint32_t> argb;
};

// false for anything that is not a readable PNG, *out is then unchanged and *error says why. Never throws.
bool decode_png(ByteView data, Pixels* out, std::string* error = nullptr);

// Width and height from the header alone, nothing is unpacked. false without a PNG header or above the limits.
bool png_size(ByteView data, int* width, int* height);

}  // namespace re
