// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What a game sets on its sound output, the same for re::win32::AudioOutput and re::sdl::AudioOutput. No system header.
#pragma once

namespace re {

// When the output opens no device. The render callback runs on at the pace of the clock then.
enum class Silence {
    Never,         // opens a device in background mode too
    InBackground,  // silent while the variable AudioOutputOptions::background_env is set (re/background.h)
    Always,        // silent although the game is visible (a hidden recording, a "no sound" switch)
};

struct AudioOutputOptions {
    const char* background_env = "ANVIL_BACKGROUND";  // nullptr: this default
    Silence silence = Silence::InBackground;
    // How far the output mixes ahead of what is audible. Win32 keeps it between 10 and 400 ms. SDL chooses the buffer
    // of its device itself. Without a device it is the largest block the callback is asked for, on both.
    int ahead_ms = 100;
};

}  // namespace re
