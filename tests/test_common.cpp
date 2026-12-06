#include <windows.h>

#include <cmath>
#include <cstdio>
#include <string>

#include "re/background.h"
#include "re/log.h"
#include "re/scale.h"
#include "re/test.h"
#include "re/timeline.h"

using re::test::check;

// Tabelle aus HANDBUCH.md Abschnitt 22.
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

RE_TEST(background_set_by_test_main) {
    check(re::background_mode("PROBE_BACKGROUND"), "Testprogramm im Hintergrund");
}

RE_TEST(log_writes_file) {
    char tmp[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, tmp);
    const std::string path = std::string(tmp) + "re_common_test.log";
    re::log_open(path);
    re::log_line("zahl %d", 42);
    FILE* f = std::fopen(path.c_str(), "r");
    char line[64] = {};
    if (f) {
        std::fgets(line, sizeof(line), f);
        std::fclose(f);
    }
    check(std::string(line) == "zahl 42\n", "Zeile im Log");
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
        check(t.due(1.0 / hz, 8) == 8, "Zeitraffer 8: acht Schritte je Takt");
        check(t.due(10.0) == 4, "nach einem Hänger höchstens 4 nachholen");
        t.jump(12345);
        check(t.tick() == 12345 && std::fabs(audio_start - 12345 / hz) < 1e-9, "Sprung richtet den Ton neu aus");
        check(t.due(0) == 0, "nach dem Sprung ist nichts angesammelt");
    }
}
