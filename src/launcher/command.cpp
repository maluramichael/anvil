// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/launcher/command.h"

namespace re {
namespace launcher {

std::string quote_argument(const std::string& arg) {
    if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) return arg;
    std::string out = "\"";
    size_t slashes = 0;
    for (const char c : arg) {
        if (c == '\\') {
            ++slashes;
            continue;
        }
        // Backslashes count only before a quote: doubled there, plus one for the quote itself.
        out.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
        out += c;
        slashes = 0;
    }
    out.append(slashes * 2, '\\');
    return out + '"';
}

std::string join_command_line(const std::vector<std::string>& args) {
    std::string line;
    for (const std::string& a : args) {
        if (!line.empty()) line += ' ';
        line += quote_argument(a);
    }
    return line;
}

std::vector<std::string> split_command_line(const std::string& line) {
    std::vector<std::string> out;
    std::string arg;
    bool in_arg = false, quoted = false;
    size_t slashes = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '\\') {
            ++slashes;
            in_arg = true;
            continue;
        }
        if (c == '"') {
            arg.append(slashes / 2, '\\');
            if (slashes % 2) {
                arg += '"';
            } else if (quoted && i + 1 < line.size() && line[i + 1] == '"') {
                arg += '"';  // "" inside a quoted part is one quote
                ++i;
            } else {
                quoted = !quoted;
            }
            slashes = 0;
            in_arg = true;
            continue;
        }
        arg.append(slashes, '\\');
        slashes = 0;
        if (!quoted && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
            if (in_arg) out.push_back(arg);
            arg.clear();
            in_arg = false;
            continue;
        }
        arg += c;
        in_arg = true;
    }
    arg.append(slashes, '\\');
    if (in_arg) out.push_back(arg);
    return out;
}

}  // namespace launcher
}  // namespace re
