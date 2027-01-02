// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Angle functions for everything that decides how a simulation runs: the same bits on Windows, macOS and Linux. A
// simulation amplifies the last bit of a float until something is hit on one system and missed on the other.
//
// 32-bit Windows is the reference: sin, cos, atan2 and asin of its runtime give the correctly rounded float, those of
// macOS are off by one bit in 1 to 6 percent of the calls. The versions here compute in double (error below 1e-15) and
// round once, which gives the float of 32-bit Windows. That one keeps its runtime: with the x87 unit at 24 bits
// (Direct3D sets it) MSVC computes parts of atan2_double there, which would lose the precision. 64-bit Windows has
// another runtime, which rounds sin, cos, asin and pow differently, so it takes the own versions. sqrt, fmod, floor,
// fabs and lround are exact in every runtime and stay std::.
//
// Everything takes and returns float, there is no overload for double. The caller compiles with -ffp-contract=off (gcc,
// clang), otherwise his own expressions round differently per system anyway.
#pragma once
#include <cmath>
#include <limits>

namespace re::sim_math {

namespace detail {

constexpr double kHalfPi = 1.57079632679489661923;
constexpr double kHalfPiRest = 6.123233995736766e-17;

// Taylor series for |x| <= pi/4, error below 1e-16.
inline double sin_series(double x) {
    const double q = x * x;
    double sum = 0;
    for (int n = 15; n >= 3; n -= 2) sum = (sum + 1.0) * -q / double(n * (n - 1));
    return x * (1.0 + sum);
}
inline double cos_series(double x) {
    const double q = x * x;
    double sum = 0;
    for (int n = 16; n >= 2; n -= 2) sum = (sum + 1.0) * -q / double(n * (n - 1));
    return 1.0 + sum;
}

// Sine of x + quarter * pi/2.
inline double sin_quarters(float x, int quarter) {
    // Keep the quadrant in range for extreme inputs. Infinity becomes NaN.
    const double limited = std::fabs(x) < 1e9f ? double(x) : std::fmod(double(x), 4.0 * kHalfPi);
    if (std::isnan(limited)) return limited;
    const double turns = std::floor(limited / kHalfPi + 0.5);
    // Near a zero even the low bits of pi/2 affect the rounded float.
    const double rest = std::fma(-turns, kHalfPi, limited) - turns * kHalfPiRest;
    const int quadrant = (int(turns) + quarter) & 3;
    const double value = (quadrant & 1) ? cos_series(rest) : sin_series(rest);
    return (quadrant & 2) ? -value : value;
}

// Arc tangent for 0 <= x <= 1, error below 1e-16.
inline double atan_unit(double x) {
    const bool upper = x > 0.41421356237309503;  // tan(pi/8): the rest is at most that large on both sides
    const double t = upper ? (x - 1.0) / (x + 1.0) : x;
    const double q = t * t;
    double sum = 0;
    for (int n = 41; n >= 1; n -= 2) sum = 1.0 / double(n) - q * sum;
    return t * sum + (upper ? 0.5 * kHalfPi : 0.0);
}

inline double atan2_double(double y, double x) {
    if (std::isnan(x) || std::isnan(y)) return std::numeric_limits<double>::quiet_NaN();
    const double ax = std::fabs(x), ay = std::fabs(y);
    double angle = 0;
    if (ax > 0 || ay > 0) angle = ay > ax ? kHalfPi - atan_unit(ax / ay) : atan_unit(ay / ax);
    if (std::signbit(x)) angle = 2.0 * kHalfPi - angle;
    return std::signbit(y) ? -angle : angle;
}

}  // namespace detail

// Tangent, own code on every system: for a simulation that runs with the x87 unit at 24 bits, and for every other one,
// because the runtime of Windows rounds it wrong now and then.
inline float tan(float x) {
    return float(detail::sin_quarters(x, 0) / detail::sin_quarters(x, 1));
}

// Length, own code on every system: for a simulation that runs with the x87 unit at 24 bits, where the runtime of
// Windows rounds it wrong.
inline float hypot(float x, float y) {
    return float(std::sqrt(double(x) * double(x) + double(y) * double(y)));
}

#ifdef _M_IX86  // 32-bit Windows

// Sine, for every simulation.
inline float sin(float x) {
    return std::sin(x);
}
// Cosine, for every simulation.
inline float cos(float x) {
    return std::cos(x);
}
// Angle of the direction (x, y), for every simulation.
inline float atan2(float y, float x) {
    return std::atan2(y, x);
}
// Arc sine for -1 <= x <= 1, for every simulation.
inline float asin(float x) {
    return std::asin(x);
}
// Length, on 32-bit Windows from the runtime: for a simulation that leaves the x87 unit at 53 bits and has recordings
// made with that runtime. A new simulation takes hypot.
inline float runtime_hypot(float x, float y) {
    return std::hypot(x, y);
}
// Power for x > 0, on 32-bit Windows from the runtime: for a simulation that leaves the x87 unit at 53 bits.
inline float pow(float x, float y) {
    return std::pow(x, y);
}

#else

// What each function is for stands at its 32-bit Windows version above.
inline float sin(float x) {
    return float(detail::sin_quarters(x, 0));
}
inline float cos(float x) {
    return float(detail::sin_quarters(x, 1));
}
inline float atan2(float y, float x) {
    return float(detail::atan2_double(y, x));
}
inline float asin(float x) {
    return float(detail::atan2_double(x, std::sqrt(1.0 - double(x) * double(x))));
}
inline float runtime_hypot(float x, float y) {
    return float(std::sqrt(double(x) * double(x) + double(y) * double(y)));
}
inline float pow(float x, float y) {
    return float(std::pow(double(x), double(y)));
}

#endif

}  // namespace re::sim_math
