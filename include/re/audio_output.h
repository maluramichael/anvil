// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// re::AudioOutput: the sound output of the system the game is built for, DirectSound on Windows, SDL2 elsewhere. It
// only builds where the target behind it is linked: anvil::win32 on Windows, anvil::sdl (ANVIL_SDL=ON) elsewhere.
#pragma once
#ifdef _WIN32
#include "re/win32/audio_output.h"
#else
#include "re/sdl/audio_output.h"
#endif

namespace re {

#ifdef _WIN32
using AudioOutput = win32::AudioOutput;
#else
using AudioOutput = sdl::AudioOutput;
#endif

}  // namespace re
