// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Time and pause without <windows.h>: GetTickCount, QueryPerformanceCounter and Sleep on Windows (all on XP), else
// std::chrono.
#pragma once
#include <cstdint>

namespace re {

// Milliseconds since a fixed point; wraps after 49 days, as GetTickCount. Only differences have a meaning.
uint32_t tick_ms();
// Seconds since a fixed point, high resolution and monotonic. Only differences have a meaning.
double now_seconds();
// Counter with a high resolution, for seeds of random numbers.
uint64_t high_res_counter();
uint32_t process_id();
void sleep_ms(uint32_t ms);

}  // namespace re
