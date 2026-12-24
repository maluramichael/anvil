#pragma once
// Small functions of the C++17 library for code that has to build as C++14: re::clamp, re::size, re::data. From C++17 on
// they are the ones of std. The types have their own headers: re/optional.h, re/string_view.h, re/filesystem.h.
#include <algorithm>
#include <cstddef>
#include <iterator>

// [[maybe_unused]] for a parameter or a member. MSVC in C++14 has no counterpart: re_test_main turns C4100 off there.
#if __cplusplus >= 201703L || (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L)
#define RE_MAYBE_UNUSED [[maybe_unused]]
#elif defined(__GNUC__) || defined(__clang__)
#define RE_MAYBE_UNUSED __attribute__((unused))
#else
#define RE_MAYBE_UNUSED
#endif

namespace re {

#if __cplusplus >= 201703L || (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L)
using std::clamp;
using std::data;
using std::size;
#else
template <class T>
constexpr const T& clamp(const T& v, const T& lo, const T& hi) {
    return v < lo ? lo : hi < v ? hi : v;
}

template <class C>
constexpr auto size(const C& c) -> decltype(c.size()) {
    return c.size();
}
template <class T, std::size_t N>
constexpr std::size_t size(const T (&)[N]) noexcept {
    return N;
}

template <class C>
constexpr auto data(C& c) -> decltype(c.data()) {
    return c.data();
}
template <class C>
constexpr auto data(const C& c) -> decltype(c.data()) {
    return c.data();
}
template <class T, std::size_t N>
constexpr T* data(T (&a)[N]) noexcept {
    return a;
}
#endif

}  // namespace re
