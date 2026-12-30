// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// PNG after ISO 15948: the launcher's own pictures and the screenshots. Reading is re/png.h, writing is here.
#include <utility>

#include "re/deflate.h"
#include "re/launcher/canvas.h"
#include "re/launcher/system.h"
#include "re/launcher/zip.h"
#include "re/png.h"

namespace re::launcher::ui {
namespace {

void put32(std::string* out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) *out += static_cast<char>((v >> shift) & 0xFF);
}

void chunk(std::string* out, const char* type, const std::string& data) {
    put32(out, static_cast<uint32_t>(data.size()));
    const std::string body = type + data;
    *out += body;
    put32(out, crc32(body));
}

}  // namespace

bool decode_png(const void* data, size_t size, Picture* out) {
    Pixels pixels;
    if (!re::decode_png(ByteView(static_cast<const uint8_t*>(data), size), &pixels)) return false;
    *out = {pixels.width, pixels.height, std::move(pixels.argb)};
    return true;
}

bool load_png(const std::string& path, Picture* out) {
    std::string data;
    return read_file(path, &data) && decode_png(data.data(), data.size(), out);
}

std::string encode_png(const Picture& picture) {
    if (picture.empty()) return std::string();
    bool alpha = false;
    for (const uint32_t v : picture.argb) alpha = alpha || (v >> 24) != 255;
    const size_t channels = alpha ? 4 : 3, row = static_cast<size_t>(picture.width) * channels + 1;
    std::string raw;
    raw.reserve(row * picture.height);
    for (int y = 0; y < picture.height; ++y) {
        raw += '\0';  // no filter
        for (int x = 0; x < picture.width; ++x) {
            const uint32_t v = picture.argb[static_cast<size_t>(y) * picture.width + x];
            raw += static_cast<char>(v >> 16);
            raw += static_cast<char>(v >> 8);
            raw += static_cast<char>(v);
            if (alpha) raw += static_cast<char>(v >> 24);
        }
    }
    std::string out("\x89PNG\r\n\x1a\n", 8), header;
    put32(&header, static_cast<uint32_t>(picture.width));
    put32(&header, static_cast<uint32_t>(picture.height));
    header += '\x08';
    header += alpha ? '\x06' : '\x02';
    header.append(3, '\0');
    chunk(&out, "IHDR", header);
    const std::vector<uint8_t> packed = re::zlib_compress({reinterpret_cast<const uint8_t*>(raw.data()), raw.size()});
    chunk(&out, "IDAT", std::string(packed.begin(), packed.end()));
    chunk(&out, "IEND", std::string());
    return out;
}

}  // namespace re::launcher::ui
