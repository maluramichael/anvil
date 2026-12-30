// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/os.h"

#ifdef _WIN32
#include <shellapi.h>
#endif

namespace re {

#ifdef _WIN32

namespace {

std::string utf8(const wchar_t* text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);  // with the final zero
    if (n <= 1) return std::string();
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &out[0], n, nullptr, nullptr);
    out.pop_back();
    return out;
}

}  // namespace

void set_command_line(int /*argc*/, char** /*argv*/) {}

std::vector<std::string> command_line() {
    std::vector<std::string> out;
    int n = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!arguments) return out;
    for (int i = 1; i < n; ++i) out.push_back(utf8(arguments[i]));
    LocalFree(arguments);
    return out;
}

#else

namespace {

std::vector<std::string>& stored() {
    static std::vector<std::string> arguments;
    return arguments;
}

}  // namespace

void set_command_line(int argc, char** argv) {
    stored().clear();
    for (int i = 1; i < argc; ++i) stored().emplace_back(argv[i]);
}

std::vector<std::string> command_line() {
    return stored();
}

#endif

}  // namespace re
