// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// PNG after ISO 15948: the launcher's own pictures and the screenshots. Reading uses the inflate of the zip reader.
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "re/deflate.h"
#include "re/launcher/canvas.h"
#include "re/launcher/system.h"
#include "re/launcher/zip.h"

namespace re::launcher::ui {
namespace {

constexpr uint32_t kMaxSide = 16384;
constexpr uint64_t kMaxPixels = 64u * 1024 * 1024;

uint32_t be32(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]);
}

void put32(std::string* out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) *out += static_cast<char>((v >> shift) & 0xFF);
}

void chunk(std::string* out, const char* type, const std::string& data) {
    put32(out, static_cast<uint32_t>(data.size()));
    const std::string body = type + data;
    *out += body;
    put32(out, crc32(body));
}

int paeth(int a, int b, int c) {
    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

}  // namespace

bool decode_png(const void* data, size_t size, Picture* out) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    if (size < 8 || std::memcmp(p, "\x89PNG\r\n\x1a\n", 8) != 0) return false;
    uint32_t width = 0, height = 0;
    int type = -1;
    std::string compressed, palette, transparency;
    for (size_t at = 8; at + 12 <= size;) {
        const uint32_t length = be32(p + at);
        if (length > size - at - 12) return false;
        const uint8_t* body = p + at + 8;
        const std::string name(reinterpret_cast<const char*>(p + at + 4), 4);
        if (name == "IHDR") {
            if (length < 13 || body[8] != 8 || body[12] != 0) return false;  // 8 bits, not interlaced
            width = be32(body);
            height = be32(body + 4);
            type = body[9];
        } else if (name == "PLTE") {
            palette.assign(reinterpret_cast<const char*>(body), length);
        } else if (name == "tRNS") {
            transparency.assign(reinterpret_cast<const char*>(body), length);
        } else if (name == "IDAT") {
            compressed.append(reinterpret_cast<const char*>(body), length);
        } else if (name == "IEND") {
            break;
        }
        at += 12 + length;
    }
    const size_t channels = type == 0 || type == 3 ? 1 : type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 0;
    if (!channels || !width || !height || width > kMaxSide || height > kMaxSide ||
        uint64_t(width) * height > kMaxPixels)
        return false;
    const size_t row = width * channels;
    std::string raw;
    if (compressed.size() < 6 || !inflate_raw(reinterpret_cast<const uint8_t*>(compressed.data()) + 2,
                                              compressed.size() - 6, (row + 1) * height, &raw))
        return false;

    std::vector<uint8_t> line(row), before(row);
    Picture picture{static_cast<int>(width), static_cast<int>(height), {}};
    picture.argb.resize(static_cast<size_t>(width) * height);
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* in = reinterpret_cast<const uint8_t*>(raw.data()) + y * (row + 1);
        const uint8_t filter = in[0];
        if (filter > 4) return false;
        for (size_t i = 0; i < row; ++i) {
            const int a = i >= channels ? line[i - channels] : 0, b = before[i];
            const int c = i >= channels ? before[i - channels] : 0;
            const int predicted = filter == 0   ? 0
                                  : filter == 1 ? a
                                  : filter == 2 ? b
                                  : filter == 3 ? (a + b) / 2
                                                : paeth(a, b, c);
            line[i] = static_cast<uint8_t>(in[i + 1] + predicted);
        }
        for (uint32_t x = 0; x < width; ++x) {
            const uint8_t* s = line.data() + x * channels;
            uint32_t r = s[0], g = s[0], b = s[0], a = 255;
            if (type == 2 || type == 6) g = s[1], b = s[2];
            if (type == 4) a = s[1];
            if (type == 6) a = s[3];
            if (type == 3) {
                const size_t i = s[0];
                if (i * 3 + 2 >= palette.size()) return false;
                r = static_cast<uint8_t>(palette[i * 3]);
                g = static_cast<uint8_t>(palette[i * 3 + 1]);
                b = static_cast<uint8_t>(palette[i * 3 + 2]);
                if (i < transparency.size()) a = static_cast<uint8_t>(transparency[i]);
            }
            picture.argb[static_cast<size_t>(y) * width + x] = a << 24 | r << 16 | g << 8 | b;
        }
        before = line;
    }
    *out = std::move(picture);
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
