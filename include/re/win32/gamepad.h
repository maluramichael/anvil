// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Game pads through XInput (Windows XP and up). The DLL is loaded at run time, so a program starts on a system without
// it and imports nothing from it. Does not include <windows.h>.
#pragma once
#include "re/gamepad.h"

namespace re::win32 {

// The pad on XInput user index `seat` (0..3). A pad keeps its seat until it is pulled, one plugged in later takes the
// first free one, so a game for one player takes the first seat that is present. Not present: no pad there, no XInput
// on the system, `focus_hwnd` (a HWND) is given and is not the foreground window, or background mode (environment
// variable background_env). An empty seat is asked again only after a second, because XInput is slow about it. One
// thread only.
GamepadState read_gamepad(int seat, void* focus_hwnd = nullptr, const char* background_env = "ANVIL_BACKGROUND");

}  // namespace re::win32
