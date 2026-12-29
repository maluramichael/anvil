#ifdef _WIN32
#include <windows.h>
#endif
#ifndef _WIN32
#include <sys/stat.h>
#endif
#ifdef __linux__
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "re/background.h"
#include "re/ci_path.h"
#include "re/input_log.h"
#include "re/log.h"
#include "re/mem_limit.h"
#include "re/scale.h"
#include "re/test.h"
#include "re/timeline.h"

using re::test::check;

// Tabelle der Skalierung (Fenstergrößen gegen virtuelle Flächen).
RE_TEST(scale_table) {
    struct Row {
        int w, h;
        float a, b, c;  // 640x480, 1024x768, 256x224
    };
    const Row rows[] = {{800, 600, 1, 0.781f, 2.679f}, {1280, 720, 1.5f, 0.938f, 3}, {1366, 768, 1.6f, 1, 3},
                        {1600, 900, 2, 1, 4},          {1920, 1080, 2, 1.406f, 5},   {2000, 855, 1.781f, 1, 4},
                        {2560, 1080, 2, 1.406f, 5},    {2560, 1440, 3, 2, 6},        {3440, 1440, 3, 2, 6},
                        {3840, 2160, 4, 3, 10}};
    const int virt[3][2] = {{640, 480}, {1024, 768}, {256, 224}};
    for (const Row& r : rows) {
        const float want[3] = {r.a, r.b, r.c};
        for (int i = 0; i < 3; ++i) {
            const float got = re::fit(r.w, r.h, virt[i][0], virt[i][1], true).scale;
            check(std::fabs(got - want[i]) < 0.001f, std::to_string(r.w) + "x" + std::to_string(r.h) + " auf " +
                                                         std::to_string(virt[i][0]) + ": " + std::to_string(got));
        }
    }
}

RE_TEST(scale_mouse_back) {
    const re::Fit f = re::fit(2560, 1080, 640, 480, true);
    check(std::fabs(f.to_virtual_x(f.x + 100 * f.scale) - 100) < 0.01f, "x zurück");
    check(std::fabs(f.to_virtual_y(f.y + 50 * f.scale) - 50) < 0.01f, "y zurück");
    check(f.x == std::floor(f.x) && f.y == std::floor(f.y), "Ursprung auf ganzen Pixeln");
}

RE_TEST(ci_path_finds_any_case) {
#ifdef _WIN32
    check(re::ci_path("Data\\Some.TXT") == "Data\\Some.TXT", "Windows: unchanged");
#else
    const char* temp = std::getenv("TMPDIR");  // <exe folder>/test-temp, set by the test frame
    if (!temp) return check(false, "TMPDIR is set");
    const std::string base = temp;
    ::mkdir((base + "/Ci").c_str(), 0777);
    ::mkdir((base + "/Ci/DATA").c_str(), 0777);
    if (FILE* f = std::fopen((base + "/Ci/DATA/frogPond.rbx").c_str(), "wb")) std::fclose(f);
    // The usual file system of macOS ignores case itself: every spelling opens, so the path keeps the given one.
    struct stat st;
    const bool any_case = ::stat((base + "/ci/data").c_str(), &st) == 0;
    const auto expect = [&](const std::string& path, const char* given, const char* on_disk, const char* what) {
        check(re::ci_path(base + path) == base + (any_case ? given : on_disk), what);
    };
    expect("/ci/Data/FrogPond.RBX", "/ci/Data/FrogPond.RBX", "/Ci/DATA/frogPond.rbx", "every component");
    expect("\\CI\\data", "/CI/data", "/Ci/DATA", "backslashes and a folder");
    expect("/ci/data/New/Save.dat", "/ci/data/New/Save.dat", "/Ci/DATA/New/Save.dat", "missing rest as given");
    check(::stat(re::ci_path(base + "/ci/Data/FrogPond.RBX").c_str(), &st) == 0, "the found file opens");
    check(re::ci_path("") == "", "empty");
#endif
}

RE_TEST(background_set_by_test_main) {
    check(re::background_mode("PROBE_BACKGROUND"), "Testprogramm im Hintergrund");
}

RE_TEST(log_writes_file) {
#ifdef _WIN32
    char tmp[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, tmp);
    const std::string base = tmp;
#else
    const char* dir = std::getenv("TMPDIR");
    const std::string base = std::string(dir && *dir ? dir : "/tmp") + "/";
#endif
    const std::string path = base + "re_common_test.log";
    re::log_open(path);
    re::log_line("zahl %d", 42);
    FILE* f = std::fopen(path.c_str(), "r");
    char line[64] = {};
    char* got = nullptr;
    if (f) {
        got = std::fgets(line, sizeof(line), f);
        std::fclose(f);
    }
    check(got != nullptr && std::string(line) == "zahl 42\n", "Zeile im Log");
}

RE_TEST_NEEDS(needs_missing_path, "gibt/es/nicht") {
    check(false, "darf ohne den Pfad nicht laufen");
}

RE_TEST_DATA(needs_data) {
    check(false, "darf ohne Spieldaten nicht laufen");
}

// Bild und Ton aus derselben Zeitquelle (Abschnitt 28), bei 50 und 60 Hz, mit Zeitraffer und nach einem Sprung.
RE_TEST(timeline_audio_follows_logic) {
    for (const double hz : {50.0, 60.0}) {
        re::Timeline t(hz);
        double audio_start = 0;  // ein Tonausgang, der seine Position aus der Zeitquelle ableitet
        t.on_jump([&](const re::Timeline& now) { audio_start = now.seconds(); });
        int steps = 0;
        for (int i = 0; i < 600; ++i)
            for (int n = t.due(1.0 / hz); n > 0; --n, ++steps) t.step();
        check(steps == 600, std::to_string(hz) + " Hz: 600 Takte ergeben 600 Schritte: " + std::to_string(steps));
        check(std::fabs(t.until_next() - 1.0 / hz) < 1e-6, "bis zum nächsten Takt eine Taktlänge");
        check(t.due(0.25 / hz) == 0 && std::fabs(t.until_next() - 0.75 / hz) < 1e-6, "nach einem Viertel drei Viertel");
        t.jump(t.tick());
        check(t.due(1.0 / hz, 8) == 8, "Zeitraffer 8: acht Schritte je Takt");
        check(t.due(10.0) == 4, "nach einem Hänger höchstens 4 nachholen");
        t.jump(12345);
        check(t.tick() == 12345 && std::fabs(audio_start - 12345 / hz) < 1e-9, "Sprung richtet den Ton neu aus");
        check(t.due(0) == 0, "nach dem Sprung ist nichts angesammelt");
        int heard = 0;
        {
            const re::JumpSubscription film(t, [&](const re::Timeline& now) { heard += now.why() == re::Jump::Load; });
            t.jump(1, re::Jump::Load);
        }
        t.jump(2, re::Jump::Load);
        check(heard == 1, "abgemeldeter Zuhörer hört nichts mehr");
    }
}

// Menü mit Knöpfen am Rand (re-stta): nie so aufrunden, dass etwas abgeschnitten wird.
RE_TEST(scale_without_crop) {
    check(re::fit(1600, 900, 640, 480, true).scale == 2, "mit Beschnitt Faktor 2");
    check(std::fabs(re::fit(1600, 900, 640, 480, true, 0, false).scale - 1.875f) < 0.001f, "ohne Beschnitt 1,875");
    check(re::fit(1920, 1080, 640, 480, true, 0, false).scale == 2, "abrunden bleibt ganzzahlig");
}

RE_TEST(input_log_roundtrip) {
    re::InputLog log;
    log.header["hz"] = "60";
    log.header["start"] = "room 12";
    for (int i = 0; i < 120; ++i) log.push("");
    for (int i = 0; i < 3; ++i) log.push("up a");
    re::InputLog back;
    check(re::InputLog::parse(log.save(), back), "eigene Ausgabe lesbar");
    check(back.ticks() == 123 && back.runs().size() == 2 && back.header["start"] == "room 12", "Inhalt gleich");
    check(back.at(0).empty() && back.at(120) == "up a" && back.at(122) == "up a" && back.at(123).empty(), "je Tick");
    check(back.save() == log.save(), "bytegleich");
}

RE_TEST(input_log_rejects_garbage) {
    re::InputLog out;
    out.push("bleibt");
    const char* bad[] = {"",
                         "re-input 2\n--\n",
                         "re-input 1\nhz=60\n",
                         "re-input 1\n--\n0 a\n",
                         "re-input 1\n--\nx\n",
                         "re-input 1\n--\n-1\n",
                         "re-input 1\n--\n5a\n",
                         "re-input 1\n--\n10000001\n",
                         "re-input 1\n--\n9999999\n2\n",
                         "re-input 1\nohne\n--\n"};
    for (const char* text : bad) check(!re::InputLog::parse(text, out), std::string("abgelehnt: ") + text);
    check(out.ticks() == 1, "bei Fehler unverändert");
}

#ifdef _WIN32
// test_main.cpp legt TMP/TEMP auf <exe-ordner>\test-temp, für Windows-API und CRT.
RE_TEST(own_temp_dir) {
    char path[MAX_PATH];
    const std::string api(path, GetTempPathA(MAX_PATH, path));
    check(api.size() > 11 && api.substr(api.size() - 11) == "\\test-temp\\", "GetTempPath: " + api);
    const char* env = std::getenv("TEMP");
    const std::string crt = env ? env : "";
    check(crt.size() > 10 && crt.substr(crt.size() - 10) == "\\test-temp", "getenv(TEMP): " + crt);
}
#else
// test_main_posix.cpp legt TMPDIR auf <exe-ordner>/test-temp.
RE_TEST(own_temp_dir) {
    const char* env = std::getenv("TMPDIR");
    const std::string dir = env ? env : "";
    check(dir.size() > 10 && dir.substr(dir.size() - 10) == "/test-temp", "getenv(TMPDIR): " + dir);
}
#endif

// The limit counts memory in use, not address space: a large reservation works, an allocation over the limit fails.
// In a child process, the limit cannot be taken back. Under sanitizers limit_memory does nothing.
#if defined(__linux__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#define ANVIL_TEST_SANITIZED 1
#endif
#endif
#ifndef ANVIL_TEST_SANITIZED
RE_TEST(mem_limit_counts_memory_not_address_space) {
    const pid_t pid = fork();
    if (pid == 0) {
        setenv("ANVIL_MEM_PROBE_MB", "2048", 1);
        re::limit_memory("ANVIL_MEM_PROBE_MB");
        void* reserved =
            mmap(nullptr, std::size_t{16} << 30, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        void* volatile small = std::malloc(std::size_t{64} << 20);
        void* volatile large = std::malloc(std::size_t{3} << 30);  // untouched, uses no memory
        _exit((reserved == MAP_FAILED ? 1 : 0) | (small ? 0 : 2) | (large ? 4 : 0));
    }
    int status = 0;
    const bool ended = pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status);
    const int code = ended ? WEXITSTATUS(status) : -1;
    re::test::check(ended && !(code & 1), "mem limit: 16 GB can be reserved without use");
    re::test::check(ended && !(code & 2), "mem limit: an allocation under the limit works");
    re::test::check(ended && !(code & 4), "mem limit: an allocation over the limit fails");
}
#endif
#endif
