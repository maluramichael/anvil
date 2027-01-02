// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// re/sim_math.h gives the same bits on every system. The expected hashes are those of the 32-bit Windows build.
#include "re/sim_math.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "fpu24.h"
#include "re/test.h"

namespace sim = re::sim_math;
using re::test::check;

namespace {

uint32_t bits(float f) {
    uint32_t b = 0;
    std::memcpy(&b, &f, sizeof(b));
    return b;
}

struct Random {
    uint32_t state = 1;
    float next(float range) {  // -range .. range
        state = state * 1664525u + 1013904223u;
        return ((float(state >> 8) / 16777216.0f) * 2.0f - 1.0f) * range;
    }
};

template <class F>
uint32_t hash_of(float range, F f, int count = 300000) {
    Random random;
    uint32_t h = 2166136261u;
    for (int i = 0; i < count; ++i) {
        const float a = random.next(range);
        const float b = random.next(range);
        h = (h ^ bits(f(a, b))) * 16777619u;
    }
    return h;
}

void same(const char* name, uint32_t got, uint32_t expected) {
    char text[80];
    std::snprintf(text, sizeof(text), "%s: hash 0x%08x, expected 0x%08x", name, got, expected);
    check(got == expected, text);
}

void all_functions() {
    same("sin", hash_of(7.0f, [](float a, float) { return sim::sin(a); }), 0x0439f924u);
    same("cos", hash_of(7.0f, [](float a, float) { return sim::cos(a); }), 0xf66c21d8u);
    same("tan", hash_of(7.0f, [](float a, float) { return sim::tan(a); }), 0x0c7623f6u);
    same("atan2", hash_of(60.0f, [](float a, float b) { return sim::atan2(a, b); }), 0x8dcf8827u);
    same("asin", hash_of(1.0f, [](float a, float) { return sim::asin(a); }), 0xeaebdf7au);
    same("hypot", hash_of(60.0f, [](float a, float b) { return sim::hypot(a, b); }), 0x92b13552u);
}

}  // namespace

RE_TEST(sim_math_same_bits_everywhere) {
    all_functions();
    const re::test::Fpu24 fpu;  // as in a game after Direct3D 9 has started
    all_functions();
}

RE_TEST(sim_math_special_values) {
    const float pi = 3.14159265f;
    check(sim::atan2(0.0f, 0.0f) == 0.0f && sim::atan2(0.0f, -1.0f) == pi && sim::atan2(-0.0f, -1.0f) == -pi,
          "atan2 on the x axis");
    check(sim::atan2(1.0f, 0.0f) == pi / 2 && sim::atan2(-1.0f, 0.0f) == -pi / 2, "atan2 on the y axis");
    check(sim::asin(1.0f) == pi / 2 && sim::asin(-1.0f) == -pi / 2 && sim::asin(0.0f) == 0.0f, "asin at the ends");
    check(sim::sin(0.0f) == 0.0f && sim::cos(0.0f) == 1.0f && sim::tan(0.0f) == 0.0f, "angle 0");
    const float inf = HUGE_VALF;
    check(std::isnan(sim::sin(inf)) && std::isnan(sim::cos(inf)) && std::isnan(sim::atan2(std::nanf(""), 1.0f)),
          "infinity and NaN give NaN");
}

// Only with the x87 unit at its default of 53 bits: at 24 bits the runtime of Windows rounds hypot wrong.
RE_TEST(sim_math_runtime_variants) {
    const int count = 100000;
    const float side = 707106.0f;  // lengths up to 1e6
    same("runtime_hypot", hash_of(side, [](float a, float b) { return sim::runtime_hypot(a, b); }, count), 0x2bd6e993u);
    const auto power = [](float a, float b) { return sim::pow(std::fabs(a) * 250.0f + 0.001f, b); };
    same("pow", hash_of(4.0f, power, count), 0x88f2c25fu);
    check(sim::runtime_hypot(0.0f, 0.0f) == 0.0f && sim::runtime_hypot(3.0f, -4.0f) == 5.0f, "exact lengths");
}

RE_TEST(sim_math_spinning_angles) {
    uint32_t hash = 2166136261u;
    const auto add = [&](float value) { hash = (hash ^ bits(value)) * 16777619u; };
    for (int tick = 0; tick < 20000; ++tick) {
        const float a = tick * (2 * 3.14159265f * 64 / 4096);
        for (const float angle : {a, -a, a * 0.37f}) {
            add(sim::sin(angle));
            add(sim::cos(angle));
        }
        add(sim::atan2(static_cast<float>(tick % 141 - 70), static_cast<float>(tick % 97) - 48.5f));
        add(sim::hypot(tick * 0.013f, 100 - tick * 0.029f));
    }
    same("spinning angles", hash, 2201504760u);
}
