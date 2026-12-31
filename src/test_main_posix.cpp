// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Test framework for Linux and macOS (counterpart of test_main.cpp, same interface: re_test_main in CMake).
// <game>_test [game folder] [filter]: runs all registered cases (optionally only names containing filter). Without a
// filter the run writes test-results.json next to the file. If a case hangs longer than <GAME>_TEST_TIMEOUT_S seconds
// (default 1800, 0 off), the process exits with 124. Always runs in background mode. Memory limit: Linux
// RLIMIT_DATA (<GAME>_TEST_MEM_MB, default 4096, not under sanitizers), macOS none (re/mem_limit.h). Without the
// error dialogs and the debug heap of the Windows CRT; leaks are found there by the AddressSanitizer.
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "re/ci_path.h"
#include "re/leak_check.h"
#include "re/mem_limit.h"
#include "re/test.h"

#if !defined(RE_TEST_NAME) || !defined(RE_TEST_DATA_FILE)
#error "RE_TEST_NAME and RE_TEST_DATA_FILE are missing (CMake: re_test_main)"
#endif
#ifndef RE_TEST_DATA_DIR
#define RE_TEST_DATA_DIR ".local/game"
#endif

namespace re::test {
namespace {
int g_failures = 0;
std::map<std::string, std::pair<long long, long long>> g_progress;

std::string json_escape(const std::string& s) {
    std::string o;
    for (const char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (static_cast<unsigned char>(c) < 0x20) continue;
        o += c;
    }
    return o;
}

std::string exe_dir() {
    char buf[PATH_MAX] = {};
#ifdef __APPLE__
    uint32_t n = sizeof(buf);
    if (_NSGetExecutablePath(buf, &n) != 0) return ".";
#else
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return ".";
    buf[n] = 0;
#endif
    const std::string p(buf);
    const size_t cut = p.find_last_of('/');
    return cut == std::string::npos ? std::string(".") : p.substr(0, cut);
}

std::string results_path() {
    return exe_dir() + "/test-results.json";
}

void write_results(const std::vector<std::pair<std::string, bool>>& cases, const std::vector<std::string>& skipped) {
    const std::string path = results_path();
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "{\n  \"failures\": %d,\n  \"cases\": {", g_failures);
    for (size_t i = 0; i < cases.size(); ++i)
        std::fprintf(f, "%s\n    \"%s\": %s", i ? "," : "", json_escape(cases[i].first).c_str(),
                     cases[i].second ? "true" : "false");
    std::fprintf(f, "\n  },\n  \"skipped\": [");
    for (size_t i = 0; i < skipped.size(); ++i)
        std::fprintf(f, "%s\n    \"%s\"", i ? "," : "", json_escape(skipped[i]).c_str());
    std::fprintf(f, "\n  ],\n  \"progress\": {");
    size_t i = 0;
    for (const auto& kv : g_progress)
        std::fprintf(f, "%s\n    \"%s\": [%lld, %lld]", i++ ? "," : "", json_escape(kv.first).c_str(), kv.second.first,
                     kv.second.second);
    std::fprintf(f, "\n  }\n}\n");
    std::fclose(f);
    std::printf("Results: %s\n", path.c_str());
}

// Time limit per case (from re-nfsu; a hanging test once blocked for 9 hours there). The last line
// "== <case>" names the culprit. A watchdog thread ends the process if the case does not finish.
class Watchdog {
public:
    explicit Watchdog(unsigned long seconds) {
        if (!seconds) return;
        thread_ = std::thread([this, seconds] {
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
            while (!done_) {
                if (std::chrono::steady_clock::now() >= end) {
                    std::fputs("FAIL time limit exceeded\n", stdout);
                    std::fflush(stdout);
                    _exit(124);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        });
    }
    ~Watchdog() {
        done_ = true;
        if (thread_.joinable()) thread_.join();
    }
    Watchdog(const Watchdog&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;

private:
    std::atomic<bool> done_{false};
    std::thread thread_;
};

unsigned long timeout_seconds() {
    const char* v = std::getenv(RE_TEST_NAME "_TEST_TIMEOUT_S");
    return v && *v ? std::strtoul(v, nullptr, 10) : 1800;
}

bool exists(const char* path) {
    struct stat st;
    return ::stat(path, &st) == 0;
}

bool is_file(const std::string& path) {
    struct stat st;
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// "text" takes every case whose name contains it, "=text" only the case of exactly that name.
bool selected(const std::string& name, const std::string& filter) {
    if (!filter.empty() && filter[0] == '=') return filter.compare(1, std::string::npos, name) == 0;
    return name.find(filter) != std::string::npos;
}

void print_slowest(std::vector<std::pair<double, std::string>> times) {
    if (times.size() < 2) return;
    std::sort(times.begin(), times.end(), std::greater<>());
    times.resize((std::min)(times.size(), size_t{20}));
    std::printf("Slowest cases:\n");
    for (const auto& [seconds, name] : times) std::printf("%9.1f s  %s\n", seconds, name.c_str());
}

void run_case(const Entry& e, const std::string& game) {
    try {
        e.fn(game);
    } catch (const std::exception& ex) {
        check(false, std::string(e.name) + ": exception: " + ex.what());
    }
}

// The case under the watchdog (seconds, 0: none) and the leak check. Returns the seconds it took.
double run_timed(const Entry& e, const std::string& game, unsigned long limit) {
    const auto start = std::chrono::steady_clock::now();
    {
        Watchdog watchdog(limit);
        const long long leaked = re::leaked_bytes([&] { run_case(e, game); });
        if (leaked > 0) check(false, std::string(e.name) + ": memory leak, " + std::to_string(leaked) + " bytes");
    }
    const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - start;
    std::printf("     %.1f s\n", spent.count());
    return spent.count();
}

}  // namespace

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++g_failures;
}

void progress(const std::string& key, long long done, long long total) {
    g_progress[key] = {done, total};
    std::printf("     Fortschritt %s: %lld von %lld\n", key.c_str(), done, total);
}

}  // namespace re::test

int main(int argc, char** argv) {
    re::limit_memory(RE_TEST_NAME "_TEST_MEM_MB");
    ::setenv(RE_TEST_NAME "_BACKGROUND", "1", 1);
    // Own temp folder next to the file: otherwise two test programs (worktrees) deleted each other's files.
    const std::string temp = re::test::exe_dir() + "/test-temp";
    if (::mkdir(temp.c_str(), 0777) == 0 || errno == EEXIST) ::setenv("TMPDIR", temp.c_str(), 1);
    using namespace re::test;
    // --list: the names of all cases, for a runner that starts them one by one.
    if (argc > 1 && std::string(argv[1]) == "--list") {
        for (const Entry& e : registry()) std::printf("%s\n", e.name);
        return 0;
    }
    const std::string game = argc > 1 ? argv[1] : RE_TEST_DATA_DIR;
    const std::string filter = argc > 2 ? argv[2] : "";
    const bool have_data = is_file(re::ci_path(game + "/" RE_TEST_DATA_FILE));
    if (!have_data) std::printf("No game data in %s: cases with game data are skipped\n", game.c_str());
    // Delete the old result before a full run: after a crash no old state may be recorded.
    if (filter.empty()) std::remove(results_path().c_str());
    std::vector<std::pair<std::string, bool>> cases;
    std::vector<std::string> skipped;
    std::vector<std::pair<double, std::string>> times;
    const unsigned long limit = timeout_seconds();
    for (const Entry& e : registry()) {
        if (!selected(e.name, filter)) continue;
        if ((e.needs_data && !have_data) || (e.needs_path && !exists(e.needs_path))) {
            std::printf("== %s (übersprungen, braucht %s)\n", e.name, e.needs_path ? e.needs_path : "Spieldaten");
            skipped.emplace_back(e.name);
            continue;
        }
        std::printf("== %s\n", e.name);
        std::fflush(stdout);
        const int before = g_failures;
        times.emplace_back(run_timed(e, game, limit), e.name);
        cases.emplace_back(e.name, g_failures == before);
    }
    // A run in which nothing ran is not a green run (typo in the filter, cases not linked).
    if (cases.empty() && skipped.empty()) check(false, "kein Testfall lief");
    print_slowest(times);
    std::printf("%s (%d Fehler, %zu übersprungen)\n", g_failures ? "FEHLGESCHLAGEN" : "BESTANDEN", g_failures,
                skipped.size());
    if (filter.empty()) write_results(cases, skipped);
    return g_failures ? 1 : 0;
}
