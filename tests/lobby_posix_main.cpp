// SPDX-License-Identifier: Apache-2.0
// Testlauf für test_lobby.cpp unter Linux und macOS, ohne Windows-Rahmen (src/test_main.cpp ist Windows). Gebaut vom
// statischen Linux-Build (tests/lobby_linux.sh) und im Image anvil-lobby-base:1. Aufruf: <exe> [filter], Exit 1 bei
// einem Fehlschlag.
#include <cstdio>
#include <cstring>
#include <string>

#include "re/test.h"

namespace {
int g_failures = 0, g_checks = 0;
}

namespace re::test {
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("  FEHLER: %s\n", what.c_str());
    }
}
void progress(const std::string&, long long, long long) {}
}  // namespace re::test

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : "";
    int ran = 0;
    for (const re::test::Entry& e : re::test::registry()) {
        if (*filter && !std::strstr(e.name, filter)) continue;
        std::printf("%s\n", e.name);
        std::fflush(stdout);
        e.fn("");
        ++ran;
    }
    std::printf("%d Fälle, %d Prüfungen, %d Fehler\n", ran, g_checks, g_failures);
    return g_failures ? 1 : 0;
}
