// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Internal to win32/window.cpp and its tests: the display mode of an exclusive full screen.
#pragma once
#include <windows.h>

#include <vector>

#include "re/window_types.h"

namespace re::win32 {

// The mode with the closest size, the larger one of two equally close ones. Of that size the highest refresh rate that
// is not above desktop_hz, else the lowest. All zero for an empty list.
DisplayMode choose_mode(const std::vector<DisplayMode>& modes, int want_w, int want_h, int desktop_hz);

// The largest whole multiple of the content that is a mode and not larger than the desktop. All zero: none is.
DisplayMode choose_multiple(const std::vector<DisplayMode>& modes, int content_w, int content_h,
                            const DisplayMode& desktop);

// Sets the mode of a display, nullptr: back to the desktop's. Returns DISP_CHANGE_...
using DisplaySwitch = LONG (*)(const wchar_t* device, DEVMODEW* mode, DWORD flags);
// Tests put their own function here, so that no real screen changes. Returns the one before.
DisplaySwitch exchange_display_switch(DisplaySwitch replacement);

}  // namespace re::win32
