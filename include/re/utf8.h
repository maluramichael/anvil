// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// UTF-8, header only. Reading is lenient: a broken or cut sequence gives U+FFFD and nothing past the end is read.
// Overlong forms and surrogates are taken as they are.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace re {

// The code point that starts at *pos, *pos moves behind it. false at the end of the text, nothing is changed then.
inline bool next_code_point(std::string_view utf8, size_t* pos, char32_t* out) {
    if (*pos >= utf8.size()) return false;
    const auto byte = [&](size_t i) {
        return i < utf8.size() ? static_cast<uint32_t>(static_cast<uint8_t>(utf8[i])) : 0u;
    };
    const uint32_t first = byte(*pos);
    const int extra = first < 0x80 ? 0 : (first >> 5) == 6 ? 1 : (first >> 4) == 14 ? 2 : (first >> 3) == 30 ? 3 : -1;
    if (extra < 0) {
        ++*pos;
        *out = 0xFFFD;
        return true;
    }
    uint32_t code = extra == 0 ? first : first & (0x3Fu >> extra);
    size_t i = *pos + 1;
    for (int n = 0; n < extra; ++n, ++i) {
        if ((byte(i) & 0xC0) != 0x80) {
            *pos = i;
            *out = 0xFFFD;
            return true;
        }
        code = (code << 6) | (byte(i) & 0x3F);
    }
    *pos = i;
    *out = static_cast<char32_t>(code);
    return true;
}

inline std::vector<char32_t> code_points(std::string_view utf8) {
    std::vector<char32_t> out;
    char32_t c = 0;
    for (size_t pos = 0; next_code_point(utf8, &pos, &c);) out.push_back(c);
    return out;
}

inline void append_utf8(std::string& out, char32_t c) {
    const auto code = static_cast<uint32_t>(c);
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (code >> 18));
        out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

}  // namespace re
