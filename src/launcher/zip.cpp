// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/launcher/zip.h"

#include <algorithm>
#include <cstring>

#include "re/launcher/system.h"

namespace re {
namespace launcher {
namespace {

constexpr uint32_t kMaxEntry = 512u * 1024 * 1024;
constexpr size_t kEndSize = 22;

uint16_t le16(const std::string& s, size_t at) {
    return static_cast<uint16_t>(static_cast<uint8_t>(s[at]) | (static_cast<uint8_t>(s[at + 1]) << 8));
}

uint32_t le32(const std::string& s, size_t at) {
    return le16(s, at) | (static_cast<uint32_t>(le16(s, at + 2)) << 16);
}

void put_utf8(std::string& out, uint32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

// Code page 437, the upper half.
std::string from_cp437(const std::string& s) {
    static const uint16_t kHigh[128] = {
        0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE,
        0x00EC, 0x00C4, 0x00C5, 0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6,
        0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192, 0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA,
        0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB, 0x2591, 0x2592, 0x2593, 0x2502,
        0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510, 0x2514,
        0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550,
        0x256C, 0x2567, 0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C,
        0x2588, 0x2584, 0x258C, 0x2590, 0x2580, 0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
        0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229, 0x2261, 0x00B1, 0x2265, 0x2264, 0x2320,
        0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0};
    std::string out;
    for (const char c : s) {
        const uint8_t b = static_cast<uint8_t>(c);
        put_utf8(out, b < 128 ? b : kHigh[b - 128]);
    }
    return out;
}

bool device_name(const std::string& part) {
    std::string stem = lower(part.substr(0, part.find('.')));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" || stem == "conin$" || stem == "conout$")
        return true;
    return stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0) && stem[3] >= '0' &&
           stem[3] <= '9';
}

// ---- inflate, RFC 1951 ----

struct Bits {
    const uint8_t* in;
    size_t size, pos = 0;
    uint32_t buffer = 0;
    int count = 0;
    bool overrun = false;

    uint32_t get(int n) {
        while (count < n) {
            if (pos >= size) {
                overrun = true;
                return 0;
            }
            buffer |= static_cast<uint32_t>(in[pos++]) << count;
            count += 8;
        }
        const uint32_t v = buffer & ((1u << n) - 1);
        buffer >>= n;
        count -= n;
        return v;
    }
};

// Canonical Huffman code: how many codes of each length, and the symbols in code order.
struct Huffman {
    uint16_t count[16];
    uint16_t symbol[288];

    bool build(const uint8_t* lengths, int n) {
        std::memset(count, 0, sizeof(count));
        for (int i = 0; i < n; ++i) ++count[lengths[i]];
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left = left * 2 - count[len];
            if (left < 0) return false;  // over-subscribed
        }
        uint16_t offset[16] = {0};
        for (int len = 1; len < 15; ++len) offset[len + 1] = static_cast<uint16_t>(offset[len] + count[len]);
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbol[offset[lengths[i]]++] = static_cast<uint16_t>(i);
        return true;
    }

    // ponytail: one bit at a time, a lookup table if unpacking big mods gets noticeable
    int decode(Bits& bits) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= static_cast<int>(bits.get(1));
            if (code - first < count[len]) return symbol[index + code - first];
            index += count[len];
            first = (first + count[len]) * 2;
            code *= 2;
        }
        return -1;
    }
};

bool inflate_codes(Bits& bits, const Huffman& lit, const Huffman& dist, size_t limit, std::string& out) {
    static const uint16_t kLength[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                         31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                             2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t kDistance[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                           33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                           1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t kDistanceExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                               6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
        const int symbol = lit.decode(bits);
        if (symbol < 0 || bits.overrun) return false;
        if (symbol == 256) return true;
        if (symbol < 256) {
            if (out.size() >= limit) return false;
            out += static_cast<char>(symbol);
            continue;
        }
        if (symbol > 285) return false;
        size_t length = kLength[symbol - 257] + bits.get(kLengthExtra[symbol - 257]);
        const int d = dist.decode(bits);
        if (d < 0 || d >= 30) return false;
        const size_t back = kDistance[d] + bits.get(kDistanceExtra[d]);
        if (bits.overrun || back > out.size() || length > limit - out.size()) return false;
        while (length--) out += out[out.size() - back];
    }
}

bool dynamic_tables(Bits& bits, Huffman& lit, Huffman& dist) {
    static const uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    const int literals = static_cast<int>(bits.get(5)) + 257;
    const int distances = static_cast<int>(bits.get(5)) + 1;
    const int codes = static_cast<int>(bits.get(4)) + 4;
    if (literals > 286 || distances > 30) return false;
    uint8_t lengths[316] = {0};
    for (int i = 0; i < codes; ++i) lengths[kOrder[i]] = static_cast<uint8_t>(bits.get(3));
    Huffman code;
    if (!code.build(lengths, 19)) return false;
    std::memset(lengths, 0, sizeof(lengths));
    for (int i = 0; i < literals + distances;) {
        const int symbol = code.decode(bits);
        if (symbol < 0 || bits.overrun) return false;
        if (symbol < 16) {
            lengths[i++] = static_cast<uint8_t>(symbol);
            continue;
        }
        uint8_t value = 0;
        int repeat;
        if (symbol == 16) {
            if (i == 0) return false;
            value = lengths[i - 1];
            repeat = 3 + static_cast<int>(bits.get(2));
        } else if (symbol == 17) {
            repeat = 3 + static_cast<int>(bits.get(3));
        } else {
            repeat = 11 + static_cast<int>(bits.get(7));
        }
        if (i + repeat > literals + distances) return false;
        while (repeat--) lengths[i++] = value;
    }
    return lengths[256] != 0 && lit.build(lengths, literals) && dist.build(lengths + literals, distances);
}

}  // namespace

bool inflate_raw(const uint8_t* in, size_t in_size, size_t out_size, std::string* out) {
    Bits bits{in, in_size};
    out->clear();
    // A hostile size in the directory must not reserve memory up front.
    out->reserve(std::min<size_t>(out_size, 16u * 1024 * 1024));
    Huffman lit, dist;
    bool last = false;
    while (!last) {
        last = bits.get(1) != 0;
        const uint32_t type = bits.get(2);
        if (bits.overrun) return false;
        if (type == 0) {
            bits.buffer = 0;
            bits.count = 0;
            if (bits.size - bits.pos < 4) return false;
            const uint32_t len = in[bits.pos] | (in[bits.pos + 1] << 8);
            const uint32_t check = in[bits.pos + 2] | (in[bits.pos + 3] << 8);
            bits.pos += 4;
            if ((len ^ 0xFFFF) != check || len > bits.size - bits.pos || len > out_size - out->size()) return false;
            out->append(reinterpret_cast<const char*>(in + bits.pos), len);
            bits.pos += len;
        } else if (type == 1) {
            uint8_t lengths[288], five[30];
            for (int i = 0; i < 288; ++i)
                lengths[i] = static_cast<uint8_t>(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
            std::memset(five, 5, sizeof(five));
            lit.build(lengths, 288);
            dist.build(five, 30);
            if (!inflate_codes(bits, lit, dist, out_size, *out)) return false;
        } else if (type == 2) {
            if (!dynamic_tables(bits, lit, dist) || !inflate_codes(bits, lit, dist, out_size, *out)) return false;
        } else {
            return false;
        }
    }
    return out->size() == out_size;
}

uint32_t crc32(const std::string& data) {
    static uint32_t table[256];
    static const bool ready = [] {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        return true;
    }();
    (void)ready;
    uint32_t c = 0xFFFFFFFFu;
    for (const char b : data) c = table[(c ^ static_cast<uint8_t>(b)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

bool safe_zip_path(const std::string& name, std::string* clean) {
    clean->clear();
    if (name.empty() || name[0] == '/' || name[0] == '\\') return false;
    std::string part;
    for (size_t i = 0; i <= name.size(); ++i) {
        const char c = i < name.size() ? name[i] : '/';
        if (c != '/' && c != '\\') {
            if (static_cast<uint8_t>(c) < 32 || std::strchr(":*?\"<>|", c)) return false;
            part += c;
            continue;
        }
        if (part.empty() || part == ".") {
            part.clear();
            continue;
        }
        if (part == ".." || part.back() == '.' || part.back() == ' ' || device_name(part)) return false;
        if (!clean->empty()) *clean += '/';
        *clean += part;
        part.clear();
    }
    return !clean->empty();
}

bool Zip::open(const std::string& path, std::string* error) {
    path_ = path;
    size_ = file_size(path);
    entries_.clear();
    const auto fail = [error](const char* text) {
        if (error) *error = text;
        return false;
    };

    // The end record is followed by a comment of at most 65535 bytes: search backwards for it.
    std::string tail;
    const size_t want = static_cast<size_t>(std::min<uint64_t>(size_, kEndSize + 65535));
    if (want < kEndSize || !read_range(path, size_ - want, want, &tail)) return fail("This is not a ZIP file.");
    size_t end = tail.size() - kEndSize + 1;
    bool found = false;
    while (!found && end-- > 0) found = le32(tail, end) == 0x06054b50;
    if (!found) return fail("This is not a ZIP file.");
    if (le16(tail, end + 4) != 0 || le16(tail, end + 6) != 0) return fail("Split archives are not supported.");
    const uint16_t count = le16(tail, end + 10);
    const uint32_t dir_size = le32(tail, end + 12), dir_at = le32(tail, end + 16);
    if (count == 0xFFFF || dir_size == 0xFFFFFFFF || dir_at == 0xFFFFFFFF) return fail("ZIP64 is not supported.");
    std::string dir;
    if (static_cast<uint64_t>(dir_at) + dir_size > size_ || !read_range(path, dir_at, dir_size, &dir))
        return fail("The ZIP directory is damaged.");

    size_t at = 0;
    for (uint16_t i = 0; i < count; ++i) {
        if (dir.size() - at < 46 || le32(dir, at) != 0x02014b50) return fail("The ZIP directory is damaged.");
        ZipEntry e;
        const uint16_t made_by = le16(dir, at + 4);
        e.flags = le16(dir, at + 8);
        e.method = le16(dir, at + 10);
        e.crc = le32(dir, at + 16);
        e.packed_size = le32(dir, at + 20);
        e.size = le32(dir, at + 24);
        const size_t name_size = le16(dir, at + 28), extra = le16(dir, at + 30), comment = le16(dir, at + 32);
        const uint32_t attributes = le32(dir, at + 38);
        e.local_offset = le32(dir, at + 42);
        if (dir.size() - at - 46 < name_size + extra + comment) return fail("The ZIP directory is damaged.");
        e.name = dir.substr(at + 46, name_size);
        if (!(e.flags & 0x800)) e.name = from_cp437(e.name);
        std::replace(e.name.begin(), e.name.end(), '\\', '/');
        e.directory = !e.name.empty() && e.name.back() == '/';
        e.symlink = (made_by >> 8) == 3 && ((attributes >> 16) & 0170000) == 0120000;
        entries_.push_back(e);
        at += 46 + name_size + extra + comment;
    }
    return true;
}

bool Zip::read(const ZipEntry& e, std::string* out, std::string* error) const {
    const auto fail = [&](const char* text) {
        if (error) *error = std::string(text) + " (" + e.name + ")";
        return false;
    };
    if (e.flags & 1) return fail("The archive is encrypted");
    if (e.method != 0 && e.method != 8) return fail("Unknown compression method");
    if (e.size > kMaxEntry || e.packed_size > kMaxEntry) return fail("A file in the archive is too big");
    std::string header, packed;
    if (!read_range(path_, e.local_offset, 30, &header) || le32(header, 0) != 0x04034b50)
        return fail("The archive is damaged");
    const uint64_t at = static_cast<uint64_t>(e.local_offset) + 30 + le16(header, 26) + le16(header, 28);
    if (at + e.packed_size > size_ || !read_range(path_, at, e.packed_size, &packed))
        return fail("The archive is damaged");
    if (e.method == 0) {
        if (e.packed_size != e.size) return fail("The archive is damaged");
        out->swap(packed);
    } else if (!inflate_raw(reinterpret_cast<const uint8_t*>(packed.data()), packed.size(), e.size, out)) {
        return fail("The archive is damaged");
    }
    if (crc32(*out) != e.crc) return fail("CRC error");
    return true;
}

}  // namespace launcher
}  // namespace re
