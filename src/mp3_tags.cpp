// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// ID3 tags after https://id3.org (id3v2-00, id3v2.3.0, id3v2.4.0-structure).
#include <algorithm>
#include <cstring>
#include <vector>

#include "mp3_tag_size.h"
#include "re/mp3.h"

namespace re {
namespace {

constexpr size_t kTagHeader = 10;
constexpr size_t kId3v1Size = 128;
constexpr size_t kLongestText = 4096;  // bytes of a text frame that are read
constexpr char32_t kUnknown = 0xfffd;

struct Bytes {
    const uint8_t* data = nullptr;
    size_t size = 0;

    Bytes from(size_t at) const { return at < size ? Bytes{data + at, size - at} : Bytes{}; }
    Bytes first(size_t n) const { return {data, std::min(n, size)}; }
};

uint32_t big_endian(const uint8_t* p, int bytes, int bits) {
    uint32_t v = 0;
    for (int i = 0; i < bytes; ++i) v = (v << bits) | (p[i] & ((1u << bits) - 1));
    return v;
}

void append(std::string& out, char32_t c) {
    if (c < 0x20 || c == 0x7f) c = ' ';
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xc0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xe0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (c & 0x3f));
    } else {
        out += static_cast<char>(0xf0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
        out += static_cast<char>(0x80 | (c & 0x3f));
    }
}

// "Latin-1" is written with the Windows code page 1252 in practice: 0x80 to 0x9f are quotes and dashes there.
char32_t from_1252(uint8_t c) {
    static constexpr char16_t kHigh[32] = {0x20ac, 0xfffd, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
                                           0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0xfffd, 0x017d, 0xfffd,
                                           0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
                                           0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0xfffd, 0x017e, 0x0178};
    return c >= 0x80 && c < 0xa0 ? kHigh[c - 0x80] : c;
}

// All texts below end at the first zero; ID3v2.4 puts several values behind each other, the first one counts.
std::string latin_text(Bytes b) {
    std::string out;
    for (size_t i = 0; i < b.size && b.data[i]; ++i) append(out, from_1252(b.data[i]));
    return out;
}

std::string utf16_text(Bytes b, bool big) {
    if (b.size >= 2 && ((b.data[0] == 0xff && b.data[1] == 0xfe) || (b.data[0] == 0xfe && b.data[1] == 0xff))) {
        big = b.data[0] == 0xfe;
        b = b.from(2);
    }
    const auto unit = [&](size_t i) {
        return static_cast<char32_t>(big ? b.data[i] << 8 | b.data[i + 1] : b.data[i + 1] << 8 | b.data[i]);
    };
    std::string out;
    for (size_t i = 0; i + 1 < b.size; i += 2) {
        char32_t c = unit(i);
        if (c == 0) break;
        if (c >= 0xd800 && c < 0xe000) {
            const char32_t low = c < 0xdc00 && i + 3 < b.size ? unit(i + 2) : 0;
            const bool pair = low >= 0xdc00 && low < 0xe000;
            c = pair ? 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00) : kUnknown;
            if (pair) i += 2;
        }
        append(out, c);
    }
    return out;
}

// Length of the UTF-8 character at b, 0 if there is none.
size_t utf8_length(Bytes b) {
    const uint8_t c = b.data[0];
    const size_t n = c < 0x80                ? 1
                     : c >= 0xc2 && c < 0xe0 ? 2
                     : c >= 0xe0 && c < 0xf0 ? 3
                     : c >= 0xf0 && c < 0xf5 ? 4
                                             : 0;
    if (n > b.size) return 0;
    for (size_t i = 1; i < n; ++i)
        if ((b.data[i] & 0xc0) != 0x80) return 0;
    if (n == 3 && ((c == 0xe0 && b.data[1] < 0xa0) || (c == 0xed && b.data[1] >= 0xa0))) return 0;
    if (n == 4 && ((c == 0xf0 && b.data[1] < 0x90) || (c == 0xf4 && b.data[1] >= 0x90))) return 0;
    return n;
}

// Text that is no UTF-8 although the tag says so is read as Latin-1.
std::string utf8_text(Bytes b) {
    std::string out;
    for (size_t i = 0; i < b.size && b.data[i];) {
        const size_t n = utf8_length(b.from(i));
        if (n == 0) return latin_text(b);
        if (n == 1)
            append(out, b.data[i]);
        else
            out.append(reinterpret_cast<const char*>(b.data + i), n);
        i += n;
    }
    return out;
}

std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(' ') - a + 1);
}

// Content of a text frame: one byte for the encoding, then the text.
std::string frame_text(Bytes b) {
    if (b.size < 2) return {};
    const Bytes text = b.from(1).first(kLongestText);
    switch (b.data[0]) {
        case 0:
            return trimmed(latin_text(text));
        case 1:
            return trimmed(utf16_text(text, false));
        case 2:
            return trimmed(utf16_text(text, true));
        case 3:
            return trimmed(utf8_text(text));
        default:
            return {};
    }
}

// "Unsynchronisation": a zero was put behind every 0xff.
std::vector<uint8_t> without_padding_zeros(Bytes b) {
    std::vector<uint8_t> out;
    out.reserve(b.size);
    for (size_t i = 0; i < b.size; ++i) {
        out.push_back(b.data[i]);
        if (b.data[i] == 0xff && i + 1 < b.size && b.data[i + 1] == 0) ++i;
    }
    return out;
}

struct Frame {
    std::string id;
    Bytes content;
    unsigned format = 0;  // second flag byte
};

// Goes through the frames of a tag without its header.
class FrameReader {
public:
    FrameReader(Bytes frames, int version) : rest_(frames), version_(version) {}

    bool next(Frame& frame) {
        const size_t id_size = version_ == 2 ? 3 : 4;
        const size_t header = version_ == 2 ? 6 : 10;
        if (rest_.size < header || rest_.data[0] == 0) return false;  // 0: padding up to the end
        frame.id.assign(reinterpret_cast<const char*>(rest_.data), id_size);
        frame.format = version_ == 2 ? 0 : rest_.data[9];
        const size_t size = content_size(header);
        if (size > rest_.size - header) return false;
        frame.content = rest_.from(header).first(size);
        rest_ = rest_.from(header + size);
        return true;
    }

private:
    size_t content_size(size_t header) const {
        const uint8_t* const p = rest_.data;
        if (version_ == 2) return big_endian(p + 3, 3, 8);
        const size_t plain = big_endian(p + 4, 4, 8);
        if (version_ == 3) return plain;
        // 2.4 has 7 bits per byte, but some programs (old iTunes) wrote 8: take what leads to another frame.
        const size_t safe = big_endian(p + 4, 4, 7);
        const bool safe_bytes = ((p[4] | p[5] | p[6] | p[7]) & 0x80) == 0;
        return safe_bytes && (leads_on(header + safe) || !leads_on(header + plain)) ? safe : plain;
    }
    bool leads_on(size_t at) const {
        if (at == rest_.size) return true;
        if (at > rest_.size) return false;
        const uint8_t c = rest_.data[at];
        return c == 0 || (c >= 'A' && c <= 'Z');
    }

    Bytes rest_;
    int version_;
};

// Text of a frame of version 3 or 4 with its format flags. Compressed and encrypted ones are left out.
std::string flagged_text(const Frame& f, int version) {
    if (version == 3) return (f.format & 0xc0) ? std::string() : frame_text(f.content.from((f.format & 0x20) ? 1 : 0));
    if (f.format & 0x0c) return {};
    const Bytes content = f.content.from(((f.format & 0x40) ? 1 : 0) + ((f.format & 0x01) ? 4 : 0));
    if (!(f.format & 0x02)) return frame_text(content);
    const std::vector<uint8_t> plain = without_padding_zeros(content.first(2 * kLongestText));
    return frame_text({plain.data(), plain.size()});
}

void read_frames(Bytes frames, int version, Mp3Tags& tags) {
    FrameReader reader(frames, version);
    for (Frame f; reader.next(f);) {
        const bool title = f.id == (version == 2 ? "TT2" : "TIT2");
        if (!title && f.id != (version == 2 ? "TP1" : "TPE1")) continue;
        std::string& field = title ? tags.title : tags.artist;
        if (field.empty()) field = flagged_text(f, version);
    }
}

void read_id3v2(Bytes file, Mp3Tags& tags) {
    const size_t size = detail::id3v2_size(file.data, file.size);
    if (size <= kTagHeader) return;
    const int version = file.data[3];
    const unsigned flags = file.data[5];
    if (version < 2 || version > 4 || (version == 2 && (flags & 0x40))) return;  // 0x40 in 2.2: compressed
    Bytes frames = file.first(size).from(kTagHeader);
    std::vector<uint8_t> plain;
    if ((flags & 0x80) && version < 4) {  // 2.4 has it per frame
        plain = without_padding_zeros(frames);
        frames = {plain.data(), plain.size()};
    }
    if (version > 2 && (flags & 0x40) && frames.size >= 4) {  // extended header; its size counts itself only in 2.4
        frames = frames.from(version == 3 ? 4 + size_t{big_endian(frames.data, 4, 8)} : big_endian(frames.data, 4, 7));
    }
    read_frames(frames, version, tags);
}

void read_id3v1(Bytes file, Mp3Tags& tags) {
    if (file.size < kId3v1Size) return;
    const uint8_t* const at = file.data + (file.size - kId3v1Size);
    if (at[0] != 'T' || at[1] != 'A' || at[2] != 'G') return;
    const Bytes tag{at, kId3v1Size};
    if (tags.title.empty()) tags.title = trimmed(latin_text(tag.from(3).first(30)));
    if (tags.artist.empty()) tags.artist = trimmed(latin_text(tag.from(33).first(30)));
}

}  // namespace

size_t detail::id3v2_size(const uint8_t* data, size_t size) {
    if (size < kTagHeader || std::memcmp(data, "ID3", 3) != 0 || data[3] == 0xff || data[4] == 0xff) return 0;
    if ((data[6] | data[7] | data[8] | data[9]) & 0x80) return 0;
    const size_t footer = data[3] >= 4 && (data[5] & 0x10) ? kTagHeader : 0;
    return std::min(size, kTagHeader + big_endian(data + 6, 4, 7) + footer);
}

Mp3Tags read_mp3_tags(const uint8_t* data, size_t size) {
    Mp3Tags tags;
    read_id3v2({data, size}, tags);
    read_id3v1({data, size}, tags);
    return tags;
}

}  // namespace re
