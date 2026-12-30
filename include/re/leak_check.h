// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Leak check via the debug heap of the CRT. Only takes effect on Windows with _DEBUG (tools/check.ps1,
// RE_CHECK=leak), otherwise fn runs once and nothing is counted (Linux and macOS: AddressSanitizer with LeakSanitizer).
// fn runs twice: the first run fills statics and caches that would otherwise count as a leak. So fn must be repeatable.
// At program end the counter reports "leaks: N bytes in M measurements". tools/check.ps1 requires this line:
// a test program that does not call leaked_bytes has no leak check and must not be green.
#pragma once
#if defined(_WIN32) && defined(_DEBUG)
#define RE_LEAK_CHECK_CRT 1
#include <crtdbg.h>
#endif
#include <cstddef>
#include <cstdio>

namespace re {

#ifdef RE_LEAK_CHECK_CRT
namespace detail {

struct LeakTally {
    long long bytes = 0;
    long long measured = 0;
    ~LeakTally() { std::printf("leaks: %lld bytes in %lld measurements\n", bytes, measured); }
};

inline LeakTally& leak_tally() {
    static LeakTally tally;
    return tally;
}

}  // namespace detail
#endif

template <class Fn>
long long leaked_bytes(Fn&& fn) {
#ifdef RE_LEAK_CHECK_CRT
    detail::LeakTally& tally =
        detail::leak_tally();  // create before measuring, otherwise the registration is counted too
    fn();
    _CrtMemState before, after, diff;
    _CrtMemCheckpoint(&before);
    fn();
    _CrtMemCheckpoint(&after);
    ++tally.measured;
    if (!_CrtMemDifference(&diff, &before, &after)) return 0;
    // lSizes is unsigned: if the second run freed more than it allocated, the difference is negative.
    const long long bytes = static_cast<long long>(static_cast<std::ptrdiff_t>(diff.lSizes[_NORMAL_BLOCK])) +
                            static_cast<long long>(static_cast<std::ptrdiff_t>(diff.lSizes[_CLIENT_BLOCK]));
    if (bytes <= 0) return 0;
    tally.bytes += bytes;
    return bytes;
#else
    fn();
    return 0;
#endif
}

}  // namespace re
