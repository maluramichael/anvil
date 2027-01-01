// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/ini.h"

#include <cstdint>
#include <locale>
#include <sstream>

#include "re/file.h"
#include "re/strings.h"

namespace re {
namespace {

#ifdef _WIN32
const char* const kEol = "\r\n";
#else
const char* const kEol = "\n";
#endif

// "[name]" of a section header, false for every other line.
bool section_of(const std::string& line, std::string* name) {
    const std::string t = trim(line);
    if (t.size() < 2 || t.front() != '[') return false;
    const size_t end = t.find(']');
    if (end == std::string::npos) return false;
    *name = trim(t.substr(1, end - 1));
    return true;
}

// UTF-16 LE without its mark to UTF-8. A lone surrogate becomes U+FFFD, a trailing odd byte is dropped.
std::string from_utf16(const std::string& bytes, size_t at) {
    const auto unit = [&](size_t i) {
        return static_cast<uint32_t>(static_cast<uint8_t>(bytes[i])) |
               static_cast<uint32_t>(static_cast<uint8_t>(bytes[i + 1])) << 8;
    };
    std::string out;
    for (size_t i = at; i + 1 < bytes.size(); i += 2) {
        uint32_t c = unit(i);
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < bytes.size() && unit(i + 2) >= 0xDC00 && unit(i + 2) < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (unit(i + 2) - 0xDC00);
            i += 2;
        } else if (c >= 0xD800 && c < 0xE000) {
            c = 0xFFFD;
        }
        if (c < 0x80) {
            out += static_cast<char>(c);
            continue;
        }
        const int extra = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        out += static_cast<char>((0xFF00u >> (extra + 1) & 0xFF) | c >> (6 * extra));
        for (int k = extra - 1; k >= 0; --k) out += static_cast<char>(0x80 | (c >> (6 * k) & 0x3F));
    }
    return out;
}

// UTF-8 to UTF-16 LE with its mark; bytes that are no UTF-8 become U+FFFD.
std::string to_utf16(const std::string& text) {
    std::string out = "\xFF\xFE";
    const auto put = [&](uint32_t u) {
        out += static_cast<char>(u & 0xFF);
        out += static_cast<char>(u >> 8);
    };
    for (size_t i = 0; i < text.size();) {
        const uint8_t lead = static_cast<uint8_t>(text[i++]);
        const int extra = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
        uint32_t c = extra ? lead & (0x3Fu >> extra) : lead;
        bool bad = !extra && lead >= 0x80;
        for (int k = 0; k < extra && !bad; ++k) {
            if (i < text.size() && (static_cast<uint8_t>(text[i]) & 0xC0) == 0x80)
                c = c << 6 | (static_cast<uint8_t>(text[i++]) & 0x3F);
            else
                bad = true;
        }
        if (bad) c = 0xFFFD;
        if (c < 0x10000) {
            put(c);
        } else {
            put(0xD800 + ((c - 0x10000) >> 10));
            put(0xDC00 + ((c - 0x10000) & 0x3FF));
        }
    }
    return out;
}

// The whole text as one number, false for anything else ("12abc", "", out of range).
template <typename T>
bool number_of(const std::string& text, T* out) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    T value{};
    if (!(in >> value) || in.peek() != std::istringstream::traits_type::eof()) return false;
    *out = value;
    return true;
}

// The value as it goes into the line: one line, and quotes that keep outer spaces (and outer quotes) as they are,
// the way the Windows profile functions read them.
std::string line_value(const std::string& value, bool keep_quotes) {
    std::string v;
    for (const char c : value)
        if (c != '\r' && c != '\n' && c != '\0') v += c;
    if (!keep_quotes && !v.empty() &&
        (v.front() == ' ' || v.back() == ' ' || (v.size() > 1 && v.front() == '"' && v.back() == '"')))
        v = '"' + v + '"';
    return v;
}

// " = " of the rules, unless the first key of the file is written without spaces.
std::string separator_for(const std::vector<std::string>& lines, const std::string& separator) {
    if (separator != " = ") return separator;
    for (const std::string& line : lines) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        return line[eq - 1] != ' ' ? "=" : separator;
    }
    return separator;
}

}  // namespace

bool IniFile::same(const std::string& a, const std::string& b) const {
    return rules_.exact_keys ? a == b : iequals(a, b);
}

void IniFile::set_utf16(bool on) {
    new_utf16_ = on;
    if (fresh_) utf16_ = bom_ = on;
}

void IniFile::parse(const std::string& source) {
    lines_.clear();
    eol_.clear();
    utf16_ = source.compare(0, 2, "\xFF\xFE") == 0;
    const std::string bytes = utf16_ ? from_utf16(source, 2) : source;
    bom_ = utf16_ || bytes.compare(0, 3, "\xEF\xBB\xBF") == 0;
    size_t pos = bom_ && !utf16_ ? 3 : 0;
    while (pos < bytes.size()) {
        size_t nl = bytes.find('\n', pos);
        if (nl == std::string::npos) nl = bytes.size();
        std::string line = bytes.substr(pos, nl - pos);
        const bool cr = !line.empty() && line.back() == '\r';
        if (cr) line.pop_back();
        if (eol_.empty() && nl < bytes.size()) eol_ = cr ? "\r\n" : "\n";
        lines_.push_back(line);
        pos = nl + 1;
    }
    fresh_ = source.empty();
    if (fresh_) utf16_ = bom_ = new_utf16_;
}

bool IniFile::load(const std::string& path) {
    std::string bytes;
    const bool ok = read_file(path, &bytes);
    parse(ok ? bytes : std::string());
    return ok;
}

std::string IniFile::text() const {
    std::string out = bom_ && !utf16_ ? "\xEF\xBB\xBF" : "";
    const std::string eol = !eol_.empty() ? eol_ : rules_.line_end ? rules_.line_end : kEol;
    for (const std::string& line : lines_) out += line + eol;
    return utf16_ ? to_utf16(out) : out;
}

bool IniFile::save(const std::string& path) const {
    return write_file(path, text());
}

std::optional<IniFile::Found> IniFile::find(const std::string& section, const std::string& key) const {
    std::string current, name;
    std::optional<Found> match;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const std::string& line = lines_[i];
        if (section_of(line, &name)) {
            current = name;
            continue;
        }
        if (!same(current, section)) continue;
        const size_t eq = line.find('=');
        const size_t first = line.find_first_not_of(" \t");
        if (eq == std::string::npos || first == std::string::npos || line[first] == ';' || line[first] == '#') continue;
        if (!same(trim(line.substr(0, eq)), key)) continue;
        size_t value = line.find_first_not_of(" \t", eq + 1);
        if (value == std::string::npos) value = line.size();
        match = Found{i, value};
        if (!rules_.last_wins) break;
    }
    return match;
}

std::optional<std::string> IniFile::get(const std::string& section, const std::string& key) const {
    const auto found = find(section, key);
    if (!found) return std::nullopt;
    std::string v = trim(lines_[found->line].substr(found->value));
    if (!rules_.keep_quotes && v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    return ansi_ && !bom_ ? from_ansi(v) : v;
}

int IniFile::get_int(const std::string& section, const std::string& key, int fallback) const {
    const auto v = get(section, key);
    int out = 0;
    return v && number_of(*v, &out) ? out : fallback;
}

bool IniFile::get_bool(const std::string& section, const std::string& key, bool fallback) const {
    const auto v = get(section, key);
    if (!v) return fallback;
    const std::string word = lower(*v);
    if (word == "1" || word == "true" || word == "yes" || word == "on") return true;
    if (word == "0" || word == "false" || word == "no" || word == "off") return false;
    return fallback;
}

double IniFile::get_float(const std::string& section, const std::string& key, double fallback) const {
    const auto v = get(section, key);
    double out = 0;
    return v && number_of(*v, &out) ? out : fallback;
}

bool IniFile::set_int(const std::string& section, const std::string& key, int value) {
    return set(section, key, std::to_string(value));
}

bool IniFile::set_bool(const std::string& section, const std::string& key, bool value) {
    return set(section, key, value ? "1" : "0");
}

bool IniFile::remove(const std::string& section, const std::string& key) {
    const auto found = find(section, key);
    if (!found) return false;
    lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(found->line));
    return true;
}

std::string IniFile::spelling(const std::string& section, const std::string& key) const {
    const auto found = find(section, key);
    if (!found) return {};
    const std::string& line = lines_[found->line];
    return trim(line.substr(0, line.find('=')));
}

bool IniFile::respell(const std::string& section, const std::string& key) {
    const auto found = find(section, key);
    if (!found) return false;
    std::string& line = lines_[found->line];
    const std::string old = trim(line.substr(0, line.find('=')));
    line.replace(line.find(old), old.size(), key);
    return true;
}

bool IniFile::set(const std::string& section, const std::string& key, const std::string& value) {
    std::string v = line_value(value, rules_.keep_quotes);
    if (ansi_ && !bom_) {
        std::string bytes;
        if (!to_ansi(v, &bytes)) return false;
        v = bytes;
    }
    if (const auto found = find(section, key)) {
        std::string& line = lines_[found->line];
        line = (rules_.rewrite_line ? key + rules_.separator : line.substr(0, found->value)) + v;
        return true;
    }
    // A new key: after the last non-empty line of its section.
    const std::string separator = rules_.rewrite_line ? rules_.separator : separator_for(lines_, rules_.separator);
    const std::string entry = key + separator + v;
    std::string current, name;
    bool have = section.empty();
    size_t at = 0;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const bool header = section_of(lines_[i], &name);
        if (header) current = name;
        if (!same(current, section)) continue;
        have = true;
        if (header || !trim(lines_[i]).empty()) at = i + 1;
    }
    if (!have) {
        if (!rules_.rewrite_line && !lines_.empty() && !trim(lines_.back()).empty()) lines_.emplace_back();
        lines_.push_back("[" + section + "]");
        at = lines_.size();
    }
    lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(at), entry);
    return true;
}

}  // namespace re
