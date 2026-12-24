// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// PNG after ISO 15948: the launcher's own pictures and the screenshots. Reading uses the inflate of the zip reader.
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "re/launcher/canvas.h"
#include "re/launcher/system.h"
#include "re/launcher/zip.h"

namespace re {
namespace launcher {
namespace ui {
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

// Deflate with the fixed Huffman codes and matches at three distances (the byte before, the pixel before, the row
// above): enough for the flat areas of a user interface.
class Deflate {
public:
    std::string out;
    void bits(uint32_t value, int count) {  // lowest bit first
        buffer_ |= value << used_;
        used_ += count;
        while (used_ >= 8) {
            out += static_cast<char>(buffer_ & 0xFF);
            buffer_ >>= 8;
            used_ -= 8;
        }
    }
    void code(uint32_t code, int length) {  // Huffman codes go highest bit first
        uint32_t reversed = 0;
        for (int i = 0; i < length; ++i) reversed |= ((code >> i) & 1u) << (length - 1 - i);
        bits(reversed, length);
    }
    void literal(int v) {
        if (v < 144)
            code(0x30 + v, 8);
        else if (v < 256)
            code(0x190 + v - 144, 9);
        else if (v < 280)
            code(v - 256, 7);
        else
            code(0xC0 + v - 280, 8);
    }
    void match(int length, int distance) {
        static const int kLength[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const int kLengthBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                            2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const int kDistance[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                          33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                          1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        int l = 28;
        while (kLength[l] > length) --l;
        literal(257 + l);
        bits(static_cast<uint32_t>(length - kLength[l]), kLengthBits[l]);
        int d = 29;
        while (kDistance[d] > distance) --d;
        code(static_cast<uint32_t>(d), 5);
        bits(static_cast<uint32_t>(distance - kDistance[d]), d < 4 ? 0 : d / 2 - 1);
    }
    void flush() {
        if (used_ > 0) out += static_cast<char>(buffer_ & 0xFF);
        buffer_ = 0;
        used_ = 0;
    }

private:
    uint32_t buffer_ = 0;
    int used_ = 0;
};

std::string zlib(const std::string& data, size_t pixel, size_t row) {
    Deflate d;
    d.out = "\x78\x01";
    d.bits(1, 1);  // last block
    d.bits(1, 2);  // fixed codes
    for (size_t i = 0; i < data.size();) {
        size_t best = 0, at = 0;
        for (const size_t distance : {size_t(1), pixel, row}) {
            if (distance == 0 || distance > i || distance > 32768) continue;
            size_t n = 0;
            while (n < 258 && i + n < data.size() && data[i + n] == data[i + n - distance]) ++n;
            if (n > best) best = n, at = distance;
        }
        if (best >= 3) {
            d.match(static_cast<int>(best), static_cast<int>(at));
            i += best;
        } else {
            d.literal(static_cast<uint8_t>(data[i]));
            ++i;
        }
    }
    d.literal(256);
    d.flush();
    uint32_t a = 1, b = 0;
    for (const char c : data) {
        a = (a + static_cast<uint8_t>(c)) % 65521;
        b = (b + a) % 65521;
    }
    put32(&d.out, b << 16 | a);
    return d.out;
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
    chunk(&out, "IDAT", zlib(raw, channels, row));
    chunk(&out, "IEND", std::string());
    return out;
}

}  // namespace ui
}  // namespace launcher
}  // namespace re
