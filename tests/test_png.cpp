// SPDX-License-Identifier: Apache-2.0
// re/png.h: pictures built byte by byte here, for every colour type, depth, line filter and Adam7, and broken ones.
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "re/deflate.h"
#include "re/inflate.h"
#include "re/png.h"
#include "re/test.h"

namespace {

using re::ByteView;
using re::Pixels;
using re::test::check;
using Bytes = std::vector<uint8_t>;

struct Spec {
    uint32_t width = 9, height = 9;
    int depth = 8, color_type = 6;
    bool interlaced = false;
    int filter = -1;  // 0 to 4 for every line, -1: one after the other
    Bytes palette, transparency;
};

int channels(int color_type) {
    return color_type == 2 ? 3 : color_type == 4 ? 2 : color_type == 6 ? 4 : 1;
}

// The sample c of the pixel (x, y), at full depth.
uint32_t value(const Spec& s, uint32_t x, uint32_t y, int c) {
    const uint32_t v = x * 7919 + y * 104729 + uint32_t(c) * 31337;
    return (s.depth == 16 ? v : v % 251) & ((1u << s.depth) - 1);
}

void put32(Bytes* out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out->push_back(uint8_t(v >> shift));
}

void chunk(Bytes* out, const char* type, const Bytes& body) {
    put32(out, uint32_t(body.size()));
    const size_t start = out->size();
    out->insert(out->end(), type, type + 4);
    out->insert(out->end(), body.begin(), body.end());
    put32(out, re::crc32(out->data() + start, out->size() - start));
}

// The pixels of one line, packed to the depth.
Bytes line_of(const Spec& s, uint32_t y, uint32_t x0, uint32_t dx) {
    Bytes line;
    uint32_t pending = 0;
    int bits = 0;
    for (uint32_t x = x0; x < s.width; x += dx)
        for (int c = 0; c < channels(s.color_type); ++c) {
            const uint32_t v = value(s, x, y, c);
            if (s.depth == 16) line.push_back(uint8_t(v >> 8));
            if (s.depth >= 8) {
                line.push_back(uint8_t(v));
                continue;
            }
            pending = pending << s.depth | v;
            bits += s.depth;
            if (bits == 8) {
                line.push_back(uint8_t(pending));
                pending = 0;
                bits = 0;
            }
        }
    if (bits) line.push_back(uint8_t(pending << (8 - bits)));
    return line;
}

// The image data before it is packed: per pass and line a filter byte and the filtered line.
Bytes filtered(const Spec& s) {
    static const uint32_t kAdam7[7][4] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                                          {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    static const uint32_t kWhole[4] = {0, 0, 1, 1};
    const size_t step = s.depth * channels(s.color_type) >= 8 ? size_t(s.depth * channels(s.color_type)) / 8 : 1;
    Bytes raw;
    for (int pass = 0; pass < (s.interlaced ? 7 : 1); ++pass) {
        const uint32_t* p = s.interlaced ? kAdam7[pass] : kWhole;
        if (p[0] >= s.width) continue;
        Bytes before;
        int number = 0;
        for (uint32_t y = p[1]; y < s.height; y += p[3], ++number) {
            const Bytes line = line_of(s, y, p[0], p[2]);
            before.resize(line.size());
            const int filter = s.filter >= 0 ? s.filter : number % 5;
            raw.push_back(uint8_t(filter));
            for (size_t i = 0; i < line.size(); ++i) {
                const int a = i >= step ? line[i - step] : 0, b = before[i], c = i >= step ? before[i - step] : 0;
                const int q = a + b - c;
                const int paeth = std::abs(q - a) <= std::abs(q - b) && std::abs(q - a) <= std::abs(q - c) ? a
                                  : std::abs(q - b) <= std::abs(q - c)                                     ? b
                                                                                                           : c;
                const int predicted[5] = {0, a, b, (a + b) / 2, paeth};
                raw.push_back(uint8_t(line[i] - predicted[filter]));
            }
            before = line;
        }
    }
    return raw;
}

Bytes header(const Spec& s) {
    Bytes body;
    put32(&body, s.width);
    put32(&body, s.height);
    body.insert(body.end(), {uint8_t(s.depth), uint8_t(s.color_type), 0, 0, uint8_t(s.interlaced ? 1 : 0)});
    return body;
}

Bytes png(const Spec& s, const Bytes& raw, const char* extra = nullptr) {
    Bytes out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    chunk(&out, "IHDR", header(s));
    if (extra) chunk(&out, extra, Bytes(3, 1));
    if (!s.palette.empty()) chunk(&out, "PLTE", s.palette);
    if (!s.transparency.empty()) chunk(&out, "tRNS", s.transparency);
    const Bytes packed = re::zlib_compress(ByteView(raw.data(), raw.size()));
    // Two IDAT chunks, one stream.
    const auto half = packed.begin() + std::ptrdiff_t(packed.size() / 2);
    chunk(&out, "IDAT", Bytes(packed.begin(), half));
    chunk(&out, "IDAT", Bytes(half, packed.end()));
    chunk(&out, "IEND", Bytes());
    return out;
}

Bytes png(const Spec& s) {
    return png(s, filtered(s));
}

uint32_t to8(uint32_t v, int depth) {
    return depth == 16 ? v >> 8 : v * 255 / ((1u << depth) - 1);
}

// What the decoder has to give for the pixel (x, y).
uint32_t expected(const Spec& s, uint32_t x, uint32_t y) {
    if (s.color_type == 3) {
        const size_t i = value(s, x, y, 0);
        const uint32_t a = i < s.transparency.size() ? s.transparency[i] : 255;
        return a << 24 | uint32_t(s.palette[3 * i]) << 16 | uint32_t(s.palette[3 * i + 1]) << 8 | s.palette[3 * i + 2];
    }
    uint32_t v[4] = {0, 0, 0, 0};
    for (int c = 0; c < channels(s.color_type); ++c) v[c] = to8(value(s, x, y, c), s.depth);
    const bool grey = s.color_type == 0 || s.color_type == 4;
    const uint32_t a = s.color_type == 4 ? v[1] : s.color_type == 6 ? v[3] : 255;
    return a << 24 | v[0] << 16 | (grey ? v[0] : v[1]) << 8 | (grey ? v[0] : v[2]);
}

bool read(const Bytes& file, Pixels* out, std::string* error = nullptr) {
    return re::decode_png(ByteView(file.data(), file.size()), out, error);
}

void matches(const Spec& s) {
    const std::string what = "colour type " + std::to_string(s.color_type) + ", depth " + std::to_string(s.depth) +
                             ", " + std::to_string(s.width) + " x " + std::to_string(s.height) +
                             (s.interlaced ? ", Adam7" : "") + ", filter " + std::to_string(s.filter);
    Pixels got;
    std::string error;
    bool ok = read(png(s), &got, &error) && got.width == int(s.width) && got.height == int(s.height) &&
              got.argb.size() == size_t(s.width) * s.height;
    for (uint32_t y = 0; ok && y < s.height; ++y)
        for (uint32_t x = 0; ok && x < s.width; ++x) ok = got.argb[size_t(y) * s.width + x] == expected(s, x, y);
    check(ok, what + " " + error);
}

Spec spec(int color_type, int depth) {
    Spec s;
    s.color_type = color_type;
    s.depth = depth;
    if (color_type == 3) {
        for (int i = 0; i < 1 << depth; ++i)
            s.palette.insert(s.palette.end(), {uint8_t(i), uint8_t(255 - i), uint8_t(i * 3)});
        s.transparency = {0, 128};
    }
    return s;
}

const std::vector<std::pair<int, int>> kKinds = {{0, 1}, {0, 2}, {0, 4}, {0, 8}, {0, 16}, {2, 8}, {2, 16}, {3, 1},
                                                 {3, 2}, {3, 4}, {3, 8}, {4, 8}, {4, 16}, {6, 8}, {6, 16}};

RE_TEST(png_every_colour_type_and_depth) {
    for (const auto& kind : kKinds) {
        Spec s = spec(kind.first, kind.second);
        for (const bool interlaced : {false, true}) {
            s.interlaced = interlaced;
            // Also a width that does not fill the last byte, and pictures with empty Adam7 passes.
            for (const auto& size : {std::pair<uint32_t, uint32_t>{13, 9}, {1, 1}, {3, 2}, {2, 5}}) {
                s.width = size.first;
                s.height = size.second;
                matches(s);
            }
        }
    }
}

RE_TEST(png_every_line_filter) {
    for (const auto& kind : kKinds) {
        Spec s = spec(kind.first, kind.second);
        for (s.filter = 0; s.filter <= 4; ++s.filter) matches(s);
    }
}

RE_TEST(png_adam7_size) {
    Spec s = spec(0, 8);
    s.width = s.height = 8;
    s.interlaced = true;
    check(filtered(s).size() == 79, "seven passes of an 8 x 8 grey picture are 79 bytes");
    matches(s);
}

RE_TEST(png_colour_key) {
    Pixels got;
    Spec grey = spec(0, 16);
    const uint32_t g = value(grey, 1, 0, 0);
    grey.transparency = {uint8_t(g >> 8), uint8_t(g)};
    check(read(png(grey), &got) && got.argb[1] >> 24 == 0 && got.argb[0] >> 24 == 255, "grey key");

    Spec rgb = spec(2, 8);
    for (int c = 0; c < 3; ++c) rgb.transparency.insert(rgb.transparency.end(), {0, uint8_t(value(rgb, 1, 0, c))});
    check(read(png(rgb), &got) && got.argb[1] >> 24 == 0 && got.argb[0] >> 24 == 255, "RGB key");
}

RE_TEST(png_size_from_the_header) {
    Spec s = spec(6, 8);
    s.width = 13;
    const Bytes file = png(s);
    int w = 0, h = 0;
    check(re::png_size(ByteView(file.data(), 24), &w, &h) && w == 13 && h == 9, "the first 24 bytes are enough");
    check(!re::png_size(ByteView(file.data(), 23), &w, &h), "23 bytes are not");
    check(!re::png_size(ByteView(), &w, &h), "nothing");
}

RE_TEST(png_broken_files) {
    const Spec s = spec(6, 8);
    const Bytes good = png(s);
    Pixels got;
    got.width = 7;
    const auto refused = [&](const Bytes& file, const char* why, const char* what) {
        std::string error;
        check(!read(file, &got, &error) && error.find(why) != std::string::npos, std::string(what) + ": " + error);
    };

    refused(Bytes(), "signature", "nothing");
    Bytes bad = good;
    bad[16] ^= 1;  // in IHDR
    refused(bad, "CRC", "a changed byte");
    refused(Bytes(good.begin(), good.begin() + std::ptrdiff_t(good.size() / 2)), "past the end", "half a file");
    refused(Bytes(good.begin(), good.begin() + 33), "no IDAT", "cut after the header");

    Spec large = s;
    large.width = large.height = 20000;
    refused(png(large, Bytes(16, 0)), "size 20000", "a header with 20000 x 20000");
    large.width = large.height = 16384;
    refused(png(large, Bytes(16, 0)), "size 16384", "more than 64 M pixels");
    int w = 0, h = 0;
    const Bytes claim = png(large, Bytes(16, 0));
    check(!re::png_size(ByteView(claim.data(), claim.size()), &w, &h), "png_size has the same limit");

    Bytes raw = filtered(s);
    raw.push_back(0);
    refused(png(s, raw), "zlib", "data that unpacks to more than the picture");
    raw.resize(raw.size() - 2);
    refused(png(s, raw), "too short", "data that unpacks to less");
    raw = filtered(s);
    raw[0] = 5;
    refused(png(s, raw), "line filter", "filter type 5");

    Spec indexed = spec(3, 8);
    indexed.palette.resize(3);
    refused(png(indexed), "outside the palette", "a colour index past PLTE");
    indexed.palette.clear();
    refused(png(indexed), "no PLTE", "indexed without PLTE");

    refused(png(s, filtered(s), "ABCD"), "critical", "an unknown critical chunk");
    check(got.width == 7 && got.argb.empty(), "a refused file leaves the picture alone");
    check(!read(bad, &got), "without an error text");
    check(read(png(s, filtered(s), "abCd"), &got) && got.width == 9, "an unknown ancillary chunk is passed over");
}

}  // namespace
