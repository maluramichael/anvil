// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// <game>_test.exe [game folder] [filter]: runs all registered cases (optionally only names containing filter).
// Without a filter the run writes test-results.json next to the exe (basis for tools/progress.py).
// If a case hangs longer than <GAME>_TEST_TIMEOUT_S seconds (default 1800, 0 off), the process exits with 124.
// The process first limits its memory and always runs in background mode. In a debug build (RE_CHECK=leak)
// every case runs twice, and whatever is left over from the second run is an error.
// Project settings as definitions (CMake re_test_main): RE_TEST_NAME ("SACRED"), RE_TEST_DATA_FILE (required file
// relative to the game folder), RE_TEST_DATA_DIR (default ".local/game").
#include <windows.h>

#include <crtdbg.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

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
    char buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    const std::string p(buf, n);
    const size_t cut = p.find_last_of("\\/");
    return cut == std::string::npos ? std::string(".") : p.substr(0, cut);
}

std::string results_path() {
    return exe_dir() + "\\test-results.json";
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

// CRT messages (assert, iterator check, /RTC1, abort, crash) to stderr instead of a window: a dialog would stop
// the unattended run and come to the foreground (HANDBUCH.md section 18; from re-sacredgold).
void quiet_crt() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#ifdef _DEBUG
    for (const int kind : {_CRT_ERROR, _CRT_ASSERT}) {
        _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
    }
#endif
}

// Time limit per case (from re-nfsu; a hanging test once blocked for 9 hours there). The last line
// "== <case>" names the culprit.
void CALLBACK time_up(void*, BOOLEAN) {
    std::fputs("FAIL time limit exceeded\n", stdout);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 124);
}

unsigned long timeout_ms() {
    char value[32];
    const DWORD n = GetEnvironmentVariableA(RE_TEST_NAME "_TEST_TIMEOUT_S", value, sizeof(value));
    const unsigned long seconds = n > 0 && n < sizeof(value) ? std::strtoul(value, nullptr, 10) : 1800;
    return seconds > 4000000 ? 4000000000UL : seconds * 1000;
}

bool exists(const char* path) {
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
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

// The case under the time limit (ms, 0: none) and the leak check. Returns the seconds it took.
double run_timed(const Entry& e, const std::string& game, unsigned long limit) {
    const auto start = std::chrono::steady_clock::now();
    HANDLE timer = nullptr;
    if (limit) CreateTimerQueueTimer(&timer, nullptr, time_up, nullptr, limit, 0, WT_EXECUTEONLYONCE);
    const long long leaked = re::leaked_bytes([&] { run_case(e, game); });
    if (leaked > 0) check(false, std::string(e.name) + ": memory leak, " + std::to_string(leaked) + " bytes");
    if (timer) DeleteTimerQueueTimer(nullptr, timer, nullptr);
    const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - start;
    std::printf("     %.1f s\n", spent.count());
    return spent.count();
}

// Own temp folder next to the exe: cases create folders with fixed names under %TEMP% and empty them first.
// Two test programs (worktrees, normal and ASan) deleted each other's files that way (re-sacredgold).
// Also applies to started programs. ponytail: two runs of the same exe still share the folder.
void use_own_temp() {
    char exe[MAX_PATH];
    const DWORD exe_len = GetModuleFileNameA(nullptr, exe, MAX_PATH);
    if (!exe_len || exe_len >= MAX_PATH) return;
    std::string temp(exe, exe_len);
    temp = temp.substr(0, temp.find_last_of('\\')) + "\\test-temp";
    if (!CreateDirectoryA(temp.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return;
    for (const char* var : {"TMP", "TEMP"}) {
        SetEnvironmentVariableA(var, temp.c_str());
        _putenv_s(var, temp.c_str());
    }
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
    re::test::quiet_crt();
    re::limit_memory(RE_TEST_NAME "_TEST_MEM_MB");
    SetEnvironmentVariableA(RE_TEST_NAME "_BACKGROUND", "1");  // for child processes
    _putenv_s(RE_TEST_NAME "_BACKGROUND", "1");                // for getenv in the own process
    re::test::use_own_temp();
    using namespace re::test;
    // --list: the names of all cases, for a runner that starts them one by one.
    if (argc > 1 && std::string(argv[1]) == "--list") {
        for (const Entry& e : registry()) std::printf("%s\n", e.name);
        return 0;
    }
    const std::string game = argc > 1 ? argv[1] : RE_TEST_DATA_DIR;
    const std::string filter = argc > 2 ? argv[2] : "";
    const DWORD attr = GetFileAttributesA((game + "/" RE_TEST_DATA_FILE).c_str());
    const bool have_data = attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
    if (!have_data) std::printf("No game data in %s: cases with game data are skipped\n", game.c_str());
    // Delete the old result before a full run: after a crash no old state may be recorded.
    if (filter.empty()) std::remove(results_path().c_str());
    std::vector<std::pair<std::string, bool>> cases;
    std::vector<std::string> skipped;
    std::vector<std::pair<double, std::string>> times;
    const unsigned long limit = timeout_ms();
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
