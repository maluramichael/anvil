// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Background mode for test runs while somebody is working or playing on the machine.
// On: environment variable <GAME>_BACKGROUND (any value except empty and "0"). In the project:
//   inline bool background_mode() { return re::background_mode("GAME_BACKGROUND"); }
// Effect, wherever the engine would otherwise take the foreground: window without activation outside all screens
// (kBackgroundPos, plus HWND_BOTTOM) or minimised, no fullscreen, Alt+Enter has no effect, never capture the mouse, no
// sound, no MessageBox, neither read nor write the ini.
#pragma once
#include <cstdlib>
#include <cstring>

namespace re {

// "Behind" alone is not enough: on an empty desktop or a second monitor the window is fully visible. Set x and y like
// this (SetWindowPos without SWP_NOMOVE); test: MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL) == nullptr.
constexpr int kBackgroundPos = -32000;

inline bool background_mode(const char* env_name) {
    const char* v = std::getenv(env_name);
    return v && *v && std::strcmp(v, "0") != 0;
}

}  // namespace re
