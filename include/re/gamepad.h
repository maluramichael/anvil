// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// A game pad in the numbers of XInput, the same from both readers: re/win32/gamepad.h (XInput) and re/sdl/gamepad.h
// (SDL_GameController). Which button does what is the layout of the game.
#pragma once
#include <cstdint>

namespace re {

struct GamepadState {
    bool present = false;
    std::uint16_t buttons = 0;                                      // GamepadButton bits
    std::uint8_t left_trigger = 0, right_trigger = 0;               // 0..255
    std::int16_t left_x = 0, left_y = 0, right_x = 0, right_y = 0;  // -32768..32767, up is positive
};

enum GamepadButton : std::uint16_t {
    kPadUp = 0x0001,
    kPadDown = 0x0002,
    kPadLeft = 0x0004,
    kPadRight = 0x0008,
    kPadStart = 0x0010,
    kPadBack = 0x0020,
    kPadLeftThumb = 0x0040,
    kPadRightThumb = 0x0080,
    kPadLeftShoulder = 0x0100,
    kPadRightShoulder = 0x0200,
    kPadA = 0x1000,
    kPadB = 0x2000,
    kPadX = 0x4000,
    kPadY = 0x8000,
};

// One axis of a stick as -1..1: 0 inside the dead zone, then from 0 at its edge to 1 at the end of the way. The default
// is XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE of xinput.h.
inline float stick(std::int16_t raw, int dead_zone = 7849) {
    const int distance = raw < 0 ? -raw : raw;
    if (distance <= dead_zone) return 0.0f;
    float value = static_cast<float>(distance - dead_zone) / static_cast<float>(32767 - dead_zone);
    if (value > 1.0f) value = 1.0f;  // -32768
    return raw < 0 ? -value : value;
}

// The buttons that went down between the two states.
inline std::uint16_t pressed(const GamepadState& before, const GamepadState& now) {
    return static_cast<std::uint16_t>(now.buttons & ~before.buttons);
}

}  // namespace re
