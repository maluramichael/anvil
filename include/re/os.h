// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What shared game code takes from <windows.h>. Windows: the header itself. Elsewhere: the few types, key codes and
// calls with the same names and values, in the global namespace as on Windows. Everything else of Win32 stays in the
// game that needs it.
#pragma once
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// Empty macros of <windows.h> that break variables of the same name.
#undef near
#undef far
#else
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>

#include "re/vk.h"

using BYTE = uint8_t;
using WORD = uint16_t;
using DWORD = uint32_t;
using LONG = int32_t;
using UINT = unsigned int;
#ifndef __OBJC__  // Objective-C++ brings its own
using BOOL = int;
#endif
using HWND = void*;  // with SDL an SDL_Window*
using RECT = re::Rect;

// Window styles, only as values a game remembers (SDL has no Win32 styles).
constexpr DWORD WS_OVERLAPPEDWINDOW = 0x00CF0000;
constexpr DWORD WS_POPUP = 0x80000000;

inline DWORD GetCurrentProcessId() {
    return static_cast<DWORD>(getpid());
}

// Compare without regard to case, as the CRT of Windows. The names are reserved ones on purpose: the CRT has them.
// NOLINTBEGIN(bugprone-reserved-identifier)
inline int _stricmp(const char* a, const char* b) {
    return strcasecmp(a, b);
}
inline int _strnicmp(const char* a, const char* b, size_t n) {
    return strncasecmp(a, b, n);
}
// NOLINTEND(bugprone-reserved-identifier)

// As localtime_s of the CRT of Windows (the result comes first).
inline int localtime_s(tm* out, const time_t* t) {
    return localtime_r(t, out) ? 0 : 1;
}

// As MulDiv of Windows: a * b / c, rounded to a whole number (c != 0).
inline int MulDiv(int a, int b, int c) {
    const long long p = static_cast<long long>(a) * b;
    const long long half = c / 2;
    return static_cast<int>((p >= 0 ? p + half : p - half) / c);
}

// Virtual-key codes: games index held keys with them (letters and digits are their upper case ASCII codes).
constexpr int VK_LBUTTON = re::kVkLButton;
constexpr int VK_RBUTTON = re::kVkRButton;
constexpr int VK_CANCEL = 0x03;
constexpr int VK_MBUTTON = re::kVkMButton;
constexpr int VK_XBUTTON1 = 0x05;
constexpr int VK_XBUTTON2 = 0x06;
constexpr int VK_BACK = re::kVkBack;
constexpr int VK_TAB = re::kVkTab;
constexpr int VK_CLEAR = 0x0C;
constexpr int VK_RETURN = re::kVkReturn;
constexpr int VK_SHIFT = re::kVkShift;
constexpr int VK_CONTROL = re::kVkControl;
constexpr int VK_MENU = re::kVkMenu;
constexpr int VK_PAUSE = re::kVkPause;
constexpr int VK_CAPITAL = re::kVkCapital;
constexpr int VK_ESCAPE = re::kVkEscape;
constexpr int VK_SPACE = re::kVkSpace;
constexpr int VK_PRIOR = re::kVkPrior;
constexpr int VK_NEXT = re::kVkNext;
constexpr int VK_END = re::kVkEnd;
constexpr int VK_HOME = re::kVkHome;
constexpr int VK_LEFT = re::kVkLeft;
constexpr int VK_UP = re::kVkUp;
constexpr int VK_RIGHT = re::kVkRight;
constexpr int VK_DOWN = re::kVkDown;
constexpr int VK_INSERT = re::kVkInsert;
constexpr int VK_DELETE = re::kVkDelete;
constexpr int VK_LWIN = 0x5B;
constexpr int VK_RWIN = 0x5C;
constexpr int VK_APPS = 0x5D;
constexpr int VK_NUMPAD0 = re::kVkNumpad0;
constexpr int VK_NUMPAD1 = re::kVkNumpad1;
constexpr int VK_NUMPAD2 = re::kVkNumpad2;
constexpr int VK_NUMPAD3 = re::kVkNumpad3;
constexpr int VK_NUMPAD4 = re::kVkNumpad4;
constexpr int VK_NUMPAD5 = re::kVkNumpad5;
constexpr int VK_NUMPAD6 = re::kVkNumpad6;
constexpr int VK_NUMPAD7 = re::kVkNumpad7;
constexpr int VK_NUMPAD8 = re::kVkNumpad8;
constexpr int VK_NUMPAD9 = re::kVkNumpad9;
constexpr int VK_MULTIPLY = re::kVkMultiply;
constexpr int VK_ADD = re::kVkAdd;
constexpr int VK_SEPARATOR = re::kVkSeparator;
constexpr int VK_SUBTRACT = re::kVkSubtract;
constexpr int VK_DECIMAL = re::kVkDecimal;
constexpr int VK_DIVIDE = re::kVkDivide;
constexpr int VK_F1 = re::kVkF1;
constexpr int VK_F2 = re::kVkF2;
constexpr int VK_F3 = re::kVkF3;
constexpr int VK_F4 = re::kVkF4;
constexpr int VK_F5 = re::kVkF5;
constexpr int VK_F6 = re::kVkF6;
constexpr int VK_F7 = re::kVkF7;
constexpr int VK_F8 = re::kVkF8;
constexpr int VK_F9 = re::kVkF9;
constexpr int VK_F10 = re::kVkF10;
constexpr int VK_F11 = re::kVkF11;
constexpr int VK_F12 = re::kVkF12;
constexpr int VK_F13 = re::kVkF13;
constexpr int VK_F14 = re::kVkF14;
constexpr int VK_F15 = re::kVkF15;
constexpr int VK_F16 = re::kVkF16;
constexpr int VK_F17 = re::kVkF17;
constexpr int VK_F18 = re::kVkF18;
constexpr int VK_F19 = re::kVkF19;
constexpr int VK_F20 = re::kVkF20;
constexpr int VK_F21 = re::kVkF21;
constexpr int VK_F22 = re::kVkF22;
constexpr int VK_F23 = re::kVkF23;
constexpr int VK_F24 = re::kVkF24;
constexpr int VK_LMENU = 0xA4;
constexpr int VK_RMENU = 0xA5;
constexpr int VK_OEM_1 = re::kVkOem1;
constexpr int VK_OEM_PLUS = re::kVkOemPlus;
constexpr int VK_OEM_COMMA = re::kVkOemComma;
constexpr int VK_OEM_MINUS = re::kVkOemMinus;
constexpr int VK_OEM_PERIOD = re::kVkOemPeriod;
constexpr int VK_OEM_2 = re::kVkOem2;
constexpr int VK_OEM_3 = re::kVkOem3;
constexpr int VK_OEM_4 = re::kVkOem4;
constexpr int VK_OEM_5 = re::kVkOem5;
constexpr int VK_OEM_6 = re::kVkOem6;
constexpr int VK_OEM_7 = re::kVkOem7;
constexpr int VK_NONAME = 0xFC;
#endif

namespace re {

// The arguments of the process in UTF-8, without the program name. Outside Windows they are what set_command_line
// stored, so a game calls that first thing in main. On Windows set_command_line does nothing.
void set_command_line(int argc, char** argv);
std::vector<std::string> command_line();

}  // namespace re
