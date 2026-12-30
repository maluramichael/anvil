// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/clock.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>

#include <chrono>
#include <thread>
#endif

namespace re {

#ifdef _WIN32

uint32_t tick_ms() {
    return GetTickCount();
}

double now_seconds() {
    static const LARGE_INTEGER frequency = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) / static_cast<double>(frequency.QuadPart);
}

uint64_t high_res_counter() {
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return static_cast<uint64_t>(counter.QuadPart);
}

uint32_t process_id() {
    return GetCurrentProcessId();
}

void sleep_ms(uint32_t ms) {
    Sleep(ms);
}

#else

double now_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

uint32_t tick_ms() {
    return static_cast<uint32_t>(static_cast<uint64_t>(now_seconds() * 1000.0));
}

uint64_t high_res_counter() {
    const auto since = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(since).count());
}

uint32_t process_id() {
    return static_cast<uint32_t>(::getpid());
}

void sleep_ms(uint32_t ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

#endif

}  // namespace re
