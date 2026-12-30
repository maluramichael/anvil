// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// re::Window: the main window of the system the game is built for, Win32 on Windows, SDL2 elsewhere. It only builds
// where the target behind it is linked: anvil::win32 on Windows, anvil::sdl (ANVIL_SDL=ON) elsewhere.
#pragma once
#ifdef _WIN32
#include "re/win32/window.h"
#else
#include "re/sdl/window.h"
#endif

namespace re {

#ifdef _WIN32
using Window = win32::Window;
#else
using Window = sdl::Window;
#endif

}  // namespace re
