// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/launcher/zip.h"

#include <algorithm>
#include <cstring>

#include "re/inflate.h"
#include "re/launcher/system.h"

namespace re::launcher {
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

// Where the last end record starts in tail, npos if there is none.
size_t end_record(const std::string& tail) {
    size_t end = tail.size() - kEndSize + 1;
    while (end-- > 0)
        if (le32(tail, end) == 0x06054b50) return end;
    return std::string::npos;
}

// One record of the central directory at *at, which then points behind it. false: it is damaged.
bool read_entry(const std::string& dir, size_t* at, ZipEntry* e) {
    const size_t p = *at;
    if (dir.size() - p < 46 || le32(dir, p) != 0x02014b50) return false;
    const uint16_t made_by = le16(dir, p + 4);
    e->flags = le16(dir, p + 8);
    e->method = le16(dir, p + 10);
    e->crc = le32(dir, p + 16);
    e->packed_size = le32(dir, p + 20);
    e->size = le32(dir, p + 24);
    const size_t name_size = le16(dir, p + 28), extra = le16(dir, p + 30), comment = le16(dir, p + 32);
    const uint32_t attributes = le32(dir, p + 38);
    e->local_offset = le32(dir, p + 42);
    if (dir.size() - p - 46 < name_size + extra + comment) return false;
    e->name = dir.substr(p + 46, name_size);
    if (!(e->flags & 0x800)) e->name = from_cp437(e->name);
    std::replace(e->name.begin(), e->name.end(), '\\', '/');
    e->directory = !e->name.empty() && e->name.back() == '/';
    e->symlink = (made_by >> 8) == 3 && ((attributes >> 16) & 0170000) == 0120000;
    *at = p + 46 + name_size + extra + comment;
    return true;
}

}  // namespace

bool inflate_raw(const uint8_t* in, size_t in_size, size_t out_size, std::string* out) {
    std::vector<uint8_t> bytes;
    // A limit of 0 would mean none, so an empty entry gets 1 and the size check below.
    const bool ok = re::try_inflate_raw(ByteView(in, in_size), out_size ? out_size : 1, &bytes);
    out->assign(bytes.begin(), bytes.end());
    return ok && out->size() == out_size;
}

uint32_t crc32(const std::string& data) {
    return re::crc32(data.data(), data.size());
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
    const size_t end = end_record(tail);
    if (end == std::string::npos) return fail("This is not a ZIP file.");
    if (le16(tail, end + 4) != 0 || le16(tail, end + 6) != 0) return fail("Split archives are not supported.");
    const uint16_t count = le16(tail, end + 10);
    const uint32_t dir_size = le32(tail, end + 12), dir_at = le32(tail, end + 16);
    if (count == 0xFFFF || dir_size == 0xFFFFFFFF || dir_at == 0xFFFFFFFF) return fail("ZIP64 is not supported.");
    std::string dir;
    if (static_cast<uint64_t>(dir_at) + dir_size > size_ || !read_range(path, dir_at, dir_size, &dir))
        return fail("The ZIP directory is damaged.");

    size_t at = 0;
    for (uint16_t i = 0; i < count; ++i) {
        ZipEntry e;
        if (!read_entry(dir, &at, &e)) return fail("The ZIP directory is damaged.");
        entries_.push_back(e);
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

}  // namespace re::launcher
