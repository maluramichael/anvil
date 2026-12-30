// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Virtual-key codes with the values of Windows (letters and digits are their ASCII codes, 'A'..'Z' and '0'..'9') and
// a small rectangle, without any Windows header or global names. A game can index held keys with them on every
// platform.
#pragma once

namespace re {

struct Rect {
    int left = 0, top = 0, right = 0, bottom = 0;
};

enum Vk : int {
    kVkLButton = 0x01,  // mouse buttons, only in WindowEvent::key
    kVkRButton = 0x02,
    kVkMButton = 0x04,
    kVkBack = 0x08,
    kVkTab = 0x09,
    kVkReturn = 0x0D,
    kVkShift = 0x10,
    kVkControl = 0x11,
    kVkMenu = 0x12,  // Alt
    kVkPause = 0x13,
    kVkCapital = 0x14,  // Caps Lock
    kVkEscape = 0x1B,
    kVkSpace = 0x20,
    kVkPrior = 0x21,  // Page Up
    kVkNext = 0x22,   // Page Down
    kVkEnd = 0x23,
    kVkHome = 0x24,
    kVkLeft = 0x25,
    kVkUp = 0x26,
    kVkRight = 0x27,
    kVkDown = 0x28,
    kVkInsert = 0x2D,
    kVkDelete = 0x2E,
    kVkNumpad0 = 0x60,
    kVkNumpad1 = 0x61,
    kVkNumpad2 = 0x62,
    kVkNumpad3 = 0x63,
    kVkNumpad4 = 0x64,
    kVkNumpad5 = 0x65,
    kVkNumpad6 = 0x66,
    kVkNumpad7 = 0x67,
    kVkNumpad8 = 0x68,
    kVkNumpad9 = 0x69,
    kVkMultiply = 0x6A,
    kVkAdd = 0x6B,  // + of the number pad
    kVkSeparator = 0x6C,
    kVkSubtract = 0x6D,  // - of the number pad
    kVkDecimal = 0x6E,
    kVkDivide = 0x6F,
    kVkF1 = 0x70,
    kVkF2 = 0x71,
    kVkF3 = 0x72,
    kVkF4 = 0x73,
    kVkF5 = 0x74,
    kVkF6 = 0x75,
    kVkF7 = 0x76,
    kVkF8 = 0x77,
    kVkF9 = 0x78,
    kVkF10 = 0x79,
    kVkF11 = 0x7A,
    kVkF12 = 0x7B,
    kVkF13 = 0x7C,
    kVkF14 = 0x7D,
    kVkF15 = 0x7E,
    kVkF16 = 0x7F,
    kVkF17 = 0x80,
    kVkF18 = 0x81,
    kVkF19 = 0x82,
    kVkF20 = 0x83,
    kVkF21 = 0x84,
    kVkF22 = 0x85,
    kVkF23 = 0x86,
    kVkF24 = 0x87,
    kVkOem1 = 0xBA,  // semicolon
    kVkOemPlus = 0xBB,
    kVkOemComma = 0xBC,
    kVkOemMinus = 0xBD,
    kVkOemPeriod = 0xBE,
    kVkOem2 = 0xBF,  // slash
    kVkOem3 = 0xC0,  // backquote
    kVkOem4 = 0xDB,  // left bracket
    kVkOem5 = 0xDC,  // backslash
    kVkOem6 = 0xDD,  // right bracket
    kVkOem7 = 0xDE,  // quote
};

}  // namespace re
