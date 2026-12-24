// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// An ini file that keeps what it does not know: only the changed line is rewritten, everything else (comments, foreign
// keys, order, line ends, BOM) stays byte for byte. Sections and keys without regard to case. Lines before the first
// section header belong to section "", so plain "key = value" files work too. A UTF-16 LE file with its byte order
// mark (what the Windows profile functions write) is read and written back as UTF-16.
#pragma once
#include "re/optional.h"
#include <string>
#include <vector>

namespace re {
namespace launcher {

class IniFile {
public:
    // ansi: the file is in the ANSI code page of the system (engines that read it with GetPrivateProfileStringA),
    // otherwise UTF-8. A file with a byte order mark (UTF-8 or UTF-16 LE) is Unicode in both cases.
    explicit IniFile(bool ansi = false) : ansi_(ansi) {}

    void parse(const std::string& bytes);
    bool load(const std::string& path);  // false: missing or unreadable, then empty
    bool save(const std::string& path) const;
    std::string text() const;

    // The value in UTF-8 without surrounding quotes; the first match counts.
    re::optional<std::string> get(const std::string& section, const std::string& key) const;
    // false: the value has a character the code page of the file lacks. Line breaks are dropped.
    bool set(const std::string& section, const std::string& key, const std::string& value);

private:
    struct Found {
        size_t line;
        size_t value;  // position behind '=' and the spaces after it
    };
    re::optional<Found> find(const std::string& section, const std::string& key) const;

    std::vector<std::string> lines_;  // raw bytes without line end
    std::string eol_;
    bool ansi_;
    bool bom_ = false;    // the file starts with a byte order mark: Unicode, not the code page
    bool utf16_ = false;  // lines_ hold UTF-8, the file is UTF-16 LE
};

}  // namespace launcher
}  // namespace re
