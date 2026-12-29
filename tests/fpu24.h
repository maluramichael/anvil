// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Sets the x87 unit to 24 bits as long as the object lives, afterwards as before. Direct3D 9 does the same when a game
// creates its device, and 32-bit Windows code rounds differently from then on.
#pragma once
#ifdef _M_IX86
#include <float.h>
#endif

namespace re::test {

#ifdef _M_IX86
struct Fpu24 {
    unsigned int before = 0;
    Fpu24() {
        unsigned int now = 0;
        _controlfp_s(&before, 0, 0);
        _controlfp_s(&now, _PC_24, _MCW_PC);
    }
    ~Fpu24() {
        unsigned int now = 0;
        _controlfp_s(&now, before, _MCW_PC);
    }
    Fpu24(const Fpu24&) = delete;
    Fpu24& operator=(const Fpu24&) = delete;
};
#else
// 64-bit code does not use the x87 unit: float is always computed in single precision.
struct Fpu24 {
    Fpu24() {}
    ~Fpu24() {}  // not trivial: otherwise the compiler reports every variable as unused
    Fpu24(const Fpu24&) = delete;
    Fpu24& operator=(const Fpu24&) = delete;
};
#endif

}  // namespace re::test
