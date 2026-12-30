// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdarg>
#include <cstdio>

#include "re/log.h"
#include "win_text.h"

namespace re {
namespace {
FILE* g_log = nullptr;
}

void log_open(const std::string& path) {
    if (g_log) std::fclose(g_log);
    g_log = detail::open_file(path, "w");
}

void log_line(const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
#ifdef _WIN32
    OutputDebugStringA(buf);
    OutputDebugStringA("\n");
#else
    std::fprintf(stderr, "%s\n", buf);
#endif
    if (g_log) {
        std::fprintf(g_log, "%s\n", buf);
        std::fflush(g_log);
    }
}

}  // namespace re
