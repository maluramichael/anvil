// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/png.h"

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "re/deflate.h"
#include "re/file.h"
#include "re/inflate.h"

namespace re {
namespace {

constexpr uint32_t kMaxSide = 16384;
constexpr uint64_t kMaxPixels = 64u * 1024 * 1024;
constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

struct Header {
    uint32_t width = 0, height = 0;
    int depth = 0, color_type = 0, channels = 0;
    bool interlaced = false;
};

// What PLTE and tRNS say about the samples.
struct Colors {
    std::vector<uint32_t> palette;  // 0xAARRGGBB
    bool has_key = false;           // tRNS with colour type 0 or 2
    uint32_t key[3] = {0, 0, 0};    // grey or R, G, B at full depth
};

struct File {
    Header header;
    Colors colors;
    std::vector<uint8_t> packed;  // the IDAT chunks, one zlib stream
};

// A part of the picture: the whole one, or one of the seven of Adam7.
struct Pass {
    uint32_t x0, y0, dx, dy;
};
constexpr Pass kWhole[1] = {{0, 0, 1, 1}};
constexpr Pass kAdam7[7] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                            {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};

[[noreturn]] void fail(const std::string& what) {
    throw std::runtime_error("PNG: " + what);
}

uint32_t be32(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]);
}

uint32_t be16(const uint8_t* p) {
    return uint32_t(p[0]) << 8 | uint32_t(p[1]);
}

uint32_t argb(uint32_t a, uint32_t r, uint32_t g, uint32_t b) {
    return a << 24 | r << 16 | g << 8 | b;
}

bool has_signature(ByteView f) {
    return f.size >= sizeof(kSignature) && std::memcmp(f.data, kSignature, sizeof(kSignature)) == 0;
}

bool size_allowed(uint32_t width, uint32_t height) {
    return width && height && width <= kMaxSide && height <= kMaxSide && uint64_t(width) * height <= kMaxPixels;
}

// Samples per pixel, 0 for a colour type and depth that do not go together.
int channels_of(int color_type, int depth) {
    const bool byte_or_two = depth == 8 || depth == 16;
    const bool small = depth == 1 || depth == 2 || depth == 4 || depth == 8;
    switch (color_type) {
        case 0:
            return small || depth == 16 ? 1 : 0;
        case 2:
            return byte_or_two ? 3 : 0;
        case 3:
            return small ? 1 : 0;
        case 4:
            return byte_or_two ? 2 : 0;
        case 6:
            return byte_or_two ? 4 : 0;
        default:
            return 0;
    }
}

Header read_header(const uint8_t* body, uint32_t length) {
    if (length < 13) fail("IHDR is too short");
    Header h;
    h.width = be32(body);
    h.height = be32(body + 4);
    h.depth = body[8];
    h.color_type = body[9];
    h.channels = channels_of(h.color_type, h.depth);
    if (body[10] != 0 || body[11] != 0 || body[12] > 1) fail("unknown compression, filter or interlace method");
    h.interlaced = body[12] == 1;
    if (!h.channels) fail("colour type " + std::to_string(h.color_type) + " with depth " + std::to_string(h.depth));
    if (!size_allowed(h.width, h.height)) fail("size " + std::to_string(h.width) + " x " + std::to_string(h.height));
    return h;
}

void read_transparency(const std::vector<uint8_t>& trns, int color_type, Colors* colors) {
    if (color_type == 3) {
        for (size_t i = 0; i < trns.size() && i < colors->palette.size(); ++i)
            colors->palette[i] = (colors->palette[i] & 0x00FFFFFFu) | uint32_t(trns[i]) << 24;
    } else if (color_type == 0 && trns.size() >= 2) {
        colors->has_key = true;
        colors->key[0] = be16(trns.data());
    } else if (color_type == 2 && trns.size() >= 6) {
        colors->has_key = true;
        for (size_t c = 0; c < 3; ++c) colors->key[c] = be16(trns.data() + 2 * c);
    }
}

File read_chunks(ByteView f) {
    if (!has_signature(f)) fail("no signature");
    File file;
    std::vector<uint8_t> trns;
    for (size_t pos = sizeof(kSignature); pos + 12 <= f.size;) {
        const uint32_t length = be32(f.data + pos);
        if (length > f.size - pos - 12) fail("a chunk goes past the end of the file");
        const uint8_t* type = f.data + pos + 4;
        const uint8_t* body = type + 4;
        const std::string name(reinterpret_cast<const char*>(type), 4);
        if (re::crc32(type, size_t(length) + 4) != be32(body + length)) fail("wrong CRC in chunk " + name);
        if (name == "IHDR") {
            file.header = read_header(body, length);
        } else if (name == "PLTE") {
            if (length % 3 != 0 || length > 768) fail("broken PLTE");
            file.colors.palette.resize(length / 3);
            for (size_t i = 0; i < file.colors.palette.size(); ++i)
                file.colors.palette[i] = argb(255, body[3 * i], body[3 * i + 1], body[3 * i + 2]);
        } else if (name == "tRNS") {
            trns.assign(body, body + length);
        } else if (name == "IDAT") {
            file.packed.insert(file.packed.end(), body, body + length);
        } else if (name == "IEND") {
            break;
        } else if ((type[0] & 0x20) == 0) {
            fail("unknown critical chunk " + name);
        }
        pos += 12 + size_t(length);
    }
    if (!file.header.width) fail("no IHDR");
    if (file.packed.empty()) fail("no IDAT");
    if (file.header.color_type == 3 && file.colors.palette.empty()) fail("no PLTE");
    read_transparency(trns, file.header.color_type, &file.colors);
    return file;
}

int paeth(int a, int b, int c) {
    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

// Undoes the line filters of one pass in place: rows lines, each a filter byte and stride bytes.
void unfilter(uint8_t* data, size_t rows, size_t stride, size_t pixel_bytes) {
    const std::vector<uint8_t> zero(stride, 0);
    const uint8_t* before = zero.data();
    for (size_t y = 0; y < rows; ++y) {
        uint8_t* line = data + y * (stride + 1);
        const uint8_t filter = line[0];
        if (filter > 4) fail("unknown line filter " + std::to_string(filter));
        uint8_t* now = line + 1;
        for (size_t i = 0; i < stride; ++i) {
            const int a = i >= pixel_bytes ? now[i - pixel_bytes] : 0, b = before[i];
            const int c = i >= pixel_bytes ? before[i - pixel_bytes] : 0;
            const int predicted = filter == 0   ? 0
                                  : filter == 1 ? a
                                  : filter == 2 ? b
                                  : filter == 3 ? (a + b) / 2
                                                : paeth(a, b, c);
            now[i] = static_cast<uint8_t>(now[i] + predicted);
        }
        before = now;
    }
}

// Sample c of pixel x as it stands in the line, at full depth.
uint32_t sample(const uint8_t* line, uint32_t x, int c, const Header& h) {
    const size_t at = size_t(x) * size_t(h.channels) + size_t(c);
    if (h.depth == 8) return line[at];
    if (h.depth == 16) return be16(line + at * 2);
    const size_t bit = at * size_t(h.depth);
    const int shift = 8 - h.depth - int(bit % 8);
    return (line[bit / 8] >> shift) & ((1u << h.depth) - 1);
}

uint32_t to8(uint32_t v, int depth) {
    if (depth == 8) return v;
    if (depth == 16) return v >> 8;
    return v * 255 / ((1u << depth) - 1);
}

uint32_t pixel(const uint8_t* line, uint32_t x, const Header& h, const Colors& colors) {
    const uint32_t first = sample(line, x, 0, h);
    if (h.color_type == 3) {
        if (first >= colors.palette.size()) fail("colour index outside the palette");
        return colors.palette[first];
    }
    if (h.color_type == 0 || h.color_type == 4) {
        const uint32_t grey = to8(first, h.depth);
        const uint32_t a = h.color_type == 4                          ? to8(sample(line, x, 1, h), h.depth)
                           : colors.has_key && first == colors.key[0] ? 0
                                                                      : 255;
        return argb(a, grey, grey, grey);
    }
    const uint32_t g = sample(line, x, 1, h), b = sample(line, x, 2, h);
    const uint32_t a = h.color_type == 6 ? to8(sample(line, x, 3, h), h.depth)
                       : colors.has_key && first == colors.key[0] && g == colors.key[1] && b == colors.key[2] ? 0
                                                                                                              : 255;
    return argb(a, to8(first, h.depth), to8(g, h.depth), to8(b, h.depth));
}

uint32_t pass_width(const Header& h, const Pass& p) {
    return p.x0 < h.width ? (h.width - p.x0 + p.dx - 1) / p.dx : 0;
}

uint32_t pass_height(const Header& h, const Pass& p) {
    return p.y0 < h.height ? (h.height - p.y0 + p.dy - 1) / p.dy : 0;
}

Pixels decode(ByteView data) {
    const File file = read_chunks(data);
    const Header& h = file.header;
    const Pass* passes = h.interlaced ? kAdam7 : kWhole;
    const int pass_count = h.interlaced ? 7 : 1;
    const size_t bits = size_t(h.channels) * size_t(h.depth);

    size_t expected = 0;
    for (int i = 0; i < pass_count; ++i) {
        const size_t width = pass_width(h, passes[i]), height = pass_height(h, passes[i]);
        if (width && height) expected += height * (1 + (width * bits + 7) / 8);
    }
    // The expected size is the limit too: a small broken file cannot unpack without bound.
    std::vector<uint8_t> raw =
        re::zlib_decompress(ByteView(file.packed.data(), file.packed.size()), expected, expected);
    if (raw.size() < expected) fail("the image data is too short");

    Pixels out;
    out.width = static_cast<int>(h.width);
    out.height = static_cast<int>(h.height);
    out.argb.resize(size_t(h.width) * h.height);
    size_t offset = 0;
    for (int i = 0; i < pass_count; ++i) {
        const Pass& p = passes[i];
        const uint32_t width = pass_width(h, p), height = pass_height(h, p);
        if (!width || !height) continue;
        const size_t stride = (size_t(width) * bits + 7) / 8;
        uint8_t* base = raw.data() + offset;
        unfilter(base, height, stride, bits >= 8 ? bits / 8 : 1);
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* line = base + size_t(y) * (stride + 1) + 1;
            uint32_t* row = out.argb.data() + size_t(p.y0 + y * p.dy) * h.width;
            for (uint32_t x = 0; x < width; ++x) row[p.x0 + x * p.dx] = pixel(line, x, h, file.colors);
        }
        offset += size_t(height) * (stride + 1);
    }
    return out;
}

void put32(std::vector<uint8_t>* out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out->push_back(static_cast<uint8_t>(v >> shift));
}

void put_chunk(std::vector<uint8_t>* out, const char* type, const std::vector<uint8_t>& body) {
    put32(out, static_cast<uint32_t>(body.size()));
    const size_t start = out->size();
    out->insert(out->end(), type, type + 4);
    out->insert(out->end(), body.begin(), body.end());
    put32(out, re::crc32(out->data() + start, out->size() - start));
}

// Appends the filter byte and the filtered line: of the five filters the one whose bytes, read as signed, have the
// smallest sum of absolute values (PNG specification 12.8).
void filter_line(const std::vector<uint8_t>& now, const std::vector<uint8_t>& before, size_t pixel_bytes,
                 std::vector<uint8_t>* out) {
    std::vector<uint8_t> candidate(now.size()), best(now.size());
    uint64_t best_sum = UINT64_MAX;
    uint8_t best_filter = 0;
    for (uint8_t filter = 0; filter < 5; ++filter) {
        uint64_t sum = 0;
        for (size_t i = 0; i < now.size(); ++i) {
            const int a = i >= pixel_bytes ? now[i - pixel_bytes] : 0, b = before[i];
            const int c = i >= pixel_bytes ? before[i - pixel_bytes] : 0;
            const int predicted = filter == 0   ? 0
                                  : filter == 1 ? a
                                  : filter == 2 ? b
                                  : filter == 3 ? (a + b) / 2
                                                : paeth(a, b, c);
            const uint8_t v = static_cast<uint8_t>(now[i] - predicted);
            candidate[i] = v;
            sum += v < 128 ? v : 256 - v;
        }
        if (sum < best_sum) {
            best_sum = sum;
            best_filter = filter;
            best.swap(candidate);
        }
    }
    out->push_back(best_filter);
    out->insert(out->end(), best.begin(), best.end());
}

// The one encoder. channels is 3 or 4, fill(y, line) writes the width * channels bytes of row y.
template <typename Fill>
std::vector<uint8_t> encode(int width, int height, int channels, const Fill& fill) {
    if (width <= 0 || height <= 0 || !size_allowed(uint32_t(width), uint32_t(height))) return {};
    const size_t stride = size_t(width) * size_t(channels);
    std::vector<uint8_t> raw, now(stride), before(stride, 0);
    raw.reserve((stride + 1) * size_t(height));
    for (int y = 0; y < height; ++y) {
        fill(size_t(y), now.data());
        filter_line(now, before, size_t(channels), &raw);
        before.swap(now);
    }
    std::vector<uint8_t> out(kSignature, kSignature + sizeof(kSignature)), header;
    put32(&header, uint32_t(width));
    put32(&header, uint32_t(height));
    // Depth 8, colour type, deflate, the five filters, not interlaced.
    header.insert(header.end(), {8, static_cast<uint8_t>(channels == 4 ? 6 : 2), 0, 0, 0});
    put_chunk(&out, "IHDR", header);
    put_chunk(&out, "IDAT", re::zlib_compress(ByteView(raw.data(), raw.size())));
    put_chunk(&out, "IEND", {});
    return out;
}

std::vector<uint8_t> encode_bytes(const uint8_t* pixels, int width, int height, int channels) {
    if (!pixels) return {};
    const size_t row = size_t(width) * size_t(channels);
    return encode(width, height, channels, [&](size_t y, uint8_t* line) { std::memcpy(line, pixels + y * row, row); });
}

}  // namespace

std::vector<uint8_t> encode_png(const uint32_t* argb, int width, int height, int stride, bool alpha) {
    if (!argb || stride < 0 || (stride != 0 && stride < width)) return {};
    const size_t step = size_t(stride != 0 ? stride : width);
    const int channels = alpha ? 4 : 3;
    return encode(width, height, channels, [&](size_t y, uint8_t* line) {
        const uint32_t* row = argb + y * step;
        for (int x = 0; x < width; ++x) {
            const uint32_t v = row[x];
            *line++ = static_cast<uint8_t>(v >> 16);
            *line++ = static_cast<uint8_t>(v >> 8);
            *line++ = static_cast<uint8_t>(v);
            if (alpha) *line++ = static_cast<uint8_t>(v >> 24);
        }
    });
}

std::vector<uint8_t> encode_png_rgb(const uint8_t* rgb, int width, int height) {
    return encode_bytes(rgb, width, height, 3);
}

std::vector<uint8_t> encode_png_rgba(const uint8_t* rgba, int width, int height) {
    return encode_bytes(rgba, width, height, 4);
}

bool write_png(const std::string& utf8_path, const uint32_t* argb, int width, int height, int stride, bool alpha) {
    const std::vector<uint8_t> file = encode_png(argb, width, height, stride, alpha);
    return !file.empty() && re::write_file(utf8_path, file);
}

bool decode_png(ByteView data, Pixels* out, std::string* error) {
    try {
        *out = decode(data);
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

bool png_size(ByteView data, int* width, int* height) {
    if (data.size < 24 || !has_signature(data) || std::memcmp(data.data + 12, "IHDR", 4) != 0) return false;
    const uint32_t w = be32(data.data + 16), h = be32(data.data + 20);
    if (!size_allowed(w, h)) return false;
    *width = static_cast<int>(w);
    *height = static_cast<int>(h);
    return true;
}

}  // namespace re
