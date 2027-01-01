// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What the window classes of all platforms have in common: modes, options, the OpenGL context and the input events. No
// SDL and no <windows.h>, so game code can use the types without either.
#pragma once
#include "re/vk.h"
#include "re/window_size.h"

namespace re {

// Window, borderless (desktop-sized) or full screen. SDL has no exclusive mode switch of the display, so Exclusive is
// borderless at desktop size there; the value is kept so a game can store and offer the same three choices on every
// platform.
enum class WindowMode { Windowed, Borderless, Exclusive };

// One notch of the mouse wheel in take_wheel() and WindowEvent::value (the value of WHEEL_DELTA on Windows).
constexpr int kWheelNotch = 120;

// One input event. The window gives them in the order they arrived, keys, text, mouse and focus in one list.
//
// KeyUp and ButtonUp only come after their KeyDown or ButtonDown. FocusLost releases everything: whoever tracks held
// keys clears them there, no KeyUp or ButtonUp follows for them. The Enter of Alt+Enter is never in the list.
struct WindowEvent {
    enum class Type {
        KeyDown,
        KeyUp,
        Text,
        MouseMove,
        MouseLeave,
        ButtonDown,
        ButtonUp,
        Wheel,
        FocusGained,
        FocusLost
    };
    Type type = Type::KeyDown;
    int key = 0;   // KeyDown, KeyUp: virtual key (re/vk.h). ButtonDown, ButtonUp: kVkLButton, kVkRButton, kVkMButton
    int scan = 0;  // KeyDown, KeyUp on Windows: scan code set 1, | 0x80 if extended. SDL: 0
    int x = 0, y = 0;  // MouseMove, ButtonDown, ButtonUp, Wheel: pointer in client pixels (real pixels, not points)
    // Text: one Unicode code point, also the control codes 8 (Backspace), 9 (Tab), 13 (Enter) and 27 (Esc). Wheel:
    // units of kWheelNotch, positive away from the user; fine wheels and trackpads give parts of a notch.
    int value = 0;
    bool repeat = false;               // KeyDown: the key is held and repeats
    bool shift = false, ctrl = false;  // held at the time of the event
};

// How a window is created. The defaults are those of a normal game window.
struct WindowOptions {
    // The window gets exactly this outer rectangle and never changes its mode, for showing several windows at once.
    // Only read by the constructor. nullptr: a normal window in the middle of the screen.
    const Rect* tile = nullptr;
    const char* background_env = "ANVIL_BACKGROUND";  // variable that switches on background mode (re/background.h)
    bool visible = true;                              // false: never shown, mode changes are only recorded (tests)
    bool alt_enter_switches = true;   // false: the window does not switch itself, take_alt_enter() reports the key
    bool renderer_exclusive = false;  // Exclusive is a plain popup at the origin of the monitor, the renderer
                                      // (Direct3D 9) changes the display mode. Ignored by SDL
    bool events = false;              // fill take_events()
    bool oversize = false;            // the client area may be larger than the monitor (4K pictures). No effect where
                                      // the system refuses it; SDL never limits the size itself
    // Opt in with an INI path. Hidden, background and tiled windows skip placement persistence.
    const char* placement_file = nullptr;
    // True if the constructor size came from the launcher or command line. It takes precedence over the stored
    // size and maximized state. The saved position is still used when possible.
    bool explicit_size = false;
    // A fixed choice in client pixels. The constructor dimensions are the Automatic fallback.
    WindowSize window_size = {};
};

// OpenGL context of a window whose game draws itself.
struct GlConfig {
    // The oldest version the game can work with, the driver may give a newer one (macOS always gives 4.1). 3.3 core is
    // what re/gl/api.h needs. For the old fixed function pipeline: 2.1 with core = false.
    int major = 3;
    int minor = 3;
    bool core = true;
    int depth_bits = 24;
    int stencil_bits = 8;
    bool vsync = true;  // never in background mode, where nothing is shown
    // Background mode for this window whatever the environment says (tests that only need a context).
    bool background = false;
};

// One mode of a monitor: size as the system lists it, refresh rate in Hz (0: unknown).
struct DisplayMode {
    int width = 0, height = 0, hz = 0;
};

}  // namespace re
