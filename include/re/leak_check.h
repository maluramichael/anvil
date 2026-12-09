// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Leckprüfung über den Debug-Heap der CRT. Wirkt nur unter Windows mit _DEBUG (tools/check.ps1,
// RE_CHECK=leak), sonst läuft fn einmal und es zählt nichts (Linux und macOS: AddressSanitizer mit LeakSanitizer). fn
// läuft zweimal: der erste Lauf füllt statics und Caches, die sonst als Leck zählen. fn muss deshalb wiederholbar sein.
// Beim Programmende meldet der Zähler "leaks: N bytes in M measurements". tools/check.ps1 verlangt diese Zeile:
// ein Testprogramm, das leaked_bytes nicht aufruft, hat keine Leckprüfung und darf nicht grün sein.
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
    detail::LeakTally& tally = detail::leak_tally();  // vor dem Messen anlegen, sonst zählt die Anmeldung mit
    fn();
    _CrtMemState before, after, diff;
    _CrtMemCheckpoint(&before);
    fn();
    _CrtMemCheckpoint(&after);
    ++tally.measured;
    if (!_CrtMemDifference(&diff, &before, &after)) return 0;
    // lSizes ist vorzeichenlos: wurde im zweiten Lauf mehr freigegeben als belegt, ist die Differenz negativ.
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
