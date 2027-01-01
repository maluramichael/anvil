// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// An ini file that keeps what it does not know: only the changed line is rewritten, everything else (comments, foreign
// keys, order, line ends, BOM) stays. Lines before the first section header belong to section "", so plain
// "key = value" files work too. ';' and '#' start a comment at the start of a line only, behind a value they belong to
// it. A UTF-16 LE file with its byte order mark (what the Windows profile functions write) is read and written back as
// UTF-16.
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace re {

// How a game reads and writes its file. The defaults are what the launcher does.
struct IniRules {
    bool last_wins = false;    // of two equal keys in a section the last one counts, not the first
    bool exact_keys = false;   // keys and sections compare with case
    bool keep_quotes = false;  // get() returns the quotes, set() adds none
    // Between key and value of a new line; existing lines keep theirs (see rewrite_line). With the default " = " a new line is spaced like
    // the first assignment of the file, any other text is always written as it is.
    const char* separator = " = ";
    // A changed line becomes key + separator + value, spelled as in the call; a new section gets no empty line.
    bool rewrite_line = false;
    // For a file without a line end yet; nullptr: CRLF on Windows, LF elsewhere. An existing file keeps its own.
    const char* line_end = nullptr;
};

class IniFile {
public:
    // ansi: the file is in the ANSI code page of the system (engines that read it with GetPrivateProfileStringA),
    // otherwise UTF-8. A file with a byte order mark (UTF-8 or UTF-16 LE) is Unicode in both cases.
    explicit IniFile(bool ansi = false, const IniRules& rules = {}) : rules_(rules), ansi_(ansi) {}
    explicit IniFile(const IniRules& rules) : IniFile(false, rules) {}

    void parse(const std::string& bytes);
    bool load(const std::string& path);  // false: missing or unreadable, then empty
    bool save(const std::string& path) const;
    std::string text() const;  // the whole file as it would be saved
    // A new file (nothing or an empty file was read) is written as UTF-16 LE. Call it before the first set().
    void set_utf16(bool on);

    // The value in UTF-8 without surrounding quotes; the first match counts (IniRules change both).
    std::optional<std::string> get(const std::string& section, const std::string& key) const;
    // The fallback: the key is missing or the value is not completely of that kind.
    int get_int(const std::string& section, const std::string& key, int fallback) const;
    // 1 0 true false yes no on off, in any case.
    bool get_bool(const std::string& section, const std::string& key, bool fallback) const;
    // '.' is the point, whatever the locale.
    double get_float(const std::string& section, const std::string& key, double fallback) const;

    // false: the value has a character the code page of the file lacks. Line breaks are dropped.
    bool set(const std::string& section, const std::string& key, const std::string& value);
    bool set_int(const std::string& section, const std::string& key, int value);
    bool set_bool(const std::string& section, const std::string& key, bool value);  // writes 1 or 0
    // Deletes the line get() reads, false if there is none. An equal key elsewhere in the section stays.
    bool remove(const std::string& section, const std::string& key);
    // The key as the line get() reads spells it, "" if there is none.
    std::string spelling(const std::string& section, const std::string& key) const;
    // Spells the key in that line the way it is given here; value, spaces and place stay. false: there is none.
    bool respell(const std::string& section, const std::string& key);

private:
    struct Found {
        size_t line;
        size_t value;  // position behind '=' and the spaces after it
    };
    std::optional<Found> find(const std::string& section, const std::string& key) const;
    bool same(const std::string& a, const std::string& b) const;

    std::vector<std::string> lines_;  // raw bytes without line end
    std::string eol_;
    IniRules rules_;
    bool ansi_;
    bool bom_ = false;    // the file starts with a byte order mark: Unicode, not the code page
    bool utf16_ = false;  // lines_ hold UTF-8, the file is UTF-16 LE
    bool fresh_ = true;   // no bytes were read
    bool new_utf16_ = false;
};

}  // namespace re
