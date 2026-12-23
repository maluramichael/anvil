// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/launcher/ini.h"

#include "re/launcher/system.h"

namespace re::launcher {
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

}  // namespace

void IniFile::parse(const std::string& bytes) {
    lines_.clear();
    eol_.clear();
    bom_ = bytes.compare(0, 3, "\xEF\xBB\xBF") == 0;
    size_t pos = bom_ ? 3 : 0;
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
}

bool IniFile::load(const std::string& path) {
    std::string bytes;
    const bool ok = read_file(path, &bytes);
    parse(ok ? bytes : std::string());
    return ok;
}

std::string IniFile::text() const {
    std::string out = bom_ ? "\xEF\xBB\xBF" : "";
    for (const std::string& line : lines_) out += line + (eol_.empty() ? kEol : eol_);
    return out;
}

bool IniFile::save(const std::string& path) const {
    return write_file(path, text());
}

std::optional<IniFile::Found> IniFile::find(const std::string& section, const std::string& key) const {
    std::string current, name;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const std::string& line = lines_[i];
        if (section_of(line, &name)) {
            current = name;
            continue;
        }
        if (!iequals(current, section)) continue;
        const size_t eq = line.find('=');
        const size_t first = line.find_first_not_of(" \t");
        if (eq == std::string::npos || first == std::string::npos || line[first] == ';' || line[first] == '#') continue;
        if (!iequals(trim(line.substr(0, eq)), key)) continue;
        size_t value = line.find_first_not_of(" \t", eq + 1);
        if (value == std::string::npos) value = line.size();
        return Found{i, value};
    }
    return std::nullopt;
}

std::optional<std::string> IniFile::get(const std::string& section, const std::string& key) const {
    const auto found = find(section, key);
    if (!found) return std::nullopt;
    std::string v = trim(lines_[found->line].substr(found->value));
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    return ansi_ && !bom_ ? from_ansi(v) : v;
}

bool IniFile::set(const std::string& section, const std::string& key, const std::string& value) {
    std::string v;
    for (const char c : value)
        if (c != '\r' && c != '\n' && c != '\0') v += c;
    // Quotes keep outer spaces (and outer quotes) as they are, the way the Windows profile functions read them.
    if (!v.empty() && (v.front() == ' ' || v.back() == ' ' || (v.size() > 1 && v.front() == '"' && v.back() == '"')))
        v = '"' + v + '"';
    if (ansi_ && !bom_) {
        std::string bytes;
        if (!to_ansi(v, &bytes)) return false;
        v = bytes;
    }
    if (const auto found = find(section, key)) {
        std::string& line = lines_[found->line];
        line = line.substr(0, found->value) + v;
        return true;
    }
    // A new key: after the last non-empty line of its section, in the style of the first assignment of the file.
    bool spaced = true;
    for (const std::string& line : lines_) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        spaced = line[eq - 1] == ' ';
        break;
    }
    const std::string entry = key + (spaced ? " = " : "=") + v;
    std::string current, name;
    bool have = section.empty();
    size_t at = 0;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const bool header = section_of(lines_[i], &name);
        if (header) current = name;
        if (!iequals(current, section)) continue;
        have = true;
        if (header || !trim(lines_[i]).empty()) at = i + 1;
    }
    if (!have) {
        if (!lines_.empty() && !trim(lines_.back()).empty()) lines_.emplace_back();
        lines_.push_back("[" + section + "]");
        at = lines_.size();
    }
    lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(at), entry);
    return true;
}

}  // namespace re::launcher
