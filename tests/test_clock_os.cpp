// SPDX-License-Identifier: Apache-2.0
// re/clock.h and re/os.h.
#include <cstdint>
#include <string>
#include <vector>

#include "re/clock.h"
#include "re/os.h"
#include "re/test.h"
#include "re/vk.h"

using re::test::check;

RE_TEST(clock_never_runs_backwards) {
    double last = re::now_seconds();
    bool monotonic = true;
    for (int i = 0; i < 1000; ++i) {
        const double now = re::now_seconds();
        monotonic = monotonic && now >= last;
        last = now;
    }
    check(monotonic, "now_seconds never runs backwards");
}

RE_TEST(clock_sleeps_and_counts) {
    const double start = re::now_seconds();
    const uint32_t tick = re::tick_ms();
    const uint64_t counter = re::high_res_counter();
    re::sleep_ms(20);
    check(re::now_seconds() - start >= 0.015, "sleep_ms(20) takes at least 15 ms");
    check(re::tick_ms() - tick >= 15, "tick_ms counts milliseconds");
    check(re::high_res_counter() > counter, "high_res_counter counts up");
    check(re::process_id() != 0, "process_id");
}

RE_TEST(os_names_match_vk) {
    static_assert(sizeof(DWORD) == 4, "DWORD has 32 bit");
    check(VK_F10 == re::kVkF10, "VK_F10");
    check(VK_OEM_1 == re::kVkOem1, "VK_OEM_1");
    check(VK_ADD == re::kVkAdd && VK_SUBTRACT == re::kVkSubtract, "number pad");
    check(_stricmp("Data", "DATA") == 0, "_stricmp");
    check(MulDiv(7, 3, 2) == 11, "MulDiv rounds");
}

RE_TEST(os_command_line) {
    char program[] = "game";
    char option[] = "-data";
    char folder[] = "F\xc3\xbcnf";
    char* argv[] = {program, option, folder};
    re::set_command_line(3, argv);
    const std::vector<std::string> arguments = re::command_line();
#ifdef _WIN32
    // Windows reads the command line of the process itself.
    (void)arguments;
#else
    check(arguments == std::vector<std::string>({"-data", "F\xc3\xbcnf"}), "set_command_line round trip");
#endif
}
