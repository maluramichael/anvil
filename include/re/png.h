// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Reading and writing PNG pictures (W3C, Portable Network Graphics, second edition) without libpng or zlib.
//
// Reading: all colour types at 1 to 16 bits (16 bits are cut to 8), all five line filters, Adam7 and tRNS. Gamma,
// colour profiles and texts are passed over. A wrong chunk CRC and an unknown critical chunk are errors, and so is a
// picture with a side over 16384 or more than 64 * 1024 * 1024 pixels.
//
// Writing: 8 bit RGB or RGBA, one line filter per row, compressed by re/deflate.h. The same limits of size hold.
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

// The file of a picture of 0xAARRGGBB pixels, first row on top. stride is the distance of two rows in pixels, 0 means
// width. Without alpha the file is RGB and the top byte of a pixel is ignored, with alpha it is RGBA. Empty for a null
// pointer, a size outside the limits or a stride from 1 to width - 1 or below 0.
std::vector<uint8_t> encode_png(const uint32_t* argb, int width, int height, int stride = 0, bool alpha = false);

// The same for bytes in the order R, G, B (and A), first row on top, rows without gaps.
std::vector<uint8_t> encode_png_rgb(const uint8_t* rgb, int width, int height);
std::vector<uint8_t> encode_png_rgba(const uint8_t* rgba, int width, int height);

// encode_png written with re::write_file (re/file.h). false if there is no picture or the file cannot be written.
bool write_png(const std::string& utf8_path, const uint32_t* argb, int width, int height, int stride = 0,
               bool alpha = false);

}  // namespace re
