// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Game pads without a device: the numbers of re/gamepad.h, XInput on Windows and, with anvil::sdl, virtual controllers
// that exist only inside this process.
#include <cstdlib>

#include "re/gamepad.h"
#include "re/test.h"
#ifdef _WIN32
#include "re/win32/gamepad.h"
#endif
#ifdef ANVIL_TEST_SDL
#include <SDL.h>

#include <cstdio>

#include "re/sdl/gamepad.h"
#endif

using re::test::check;

RE_TEST(gamepad_stick) {
    check(re::stick(0) == 0.0f, "at rest");
    check(re::stick(7849) == 0.0f && re::stick(-7849) == 0.0f, "the edge of the dead zone");
    check(re::stick(7850) > 0.0f && re::stick(7850) < 0.001f && re::stick(-7850) < 0.0f, "starts at 0 behind the edge");
    check(re::stick(32767) == 1.0f && re::stick(-32767) == -1.0f && re::stick(-32768) == -1.0f, "both ends");
    check(re::stick(100, 0) > 0.0f, "a dead zone of its own");
}

RE_TEST(gamepad_pressed) {
    re::GamepadState before, now;
    before.buttons = re::kPadA | re::kPadUp;
    now.buttons = re::kPadA | re::kPadY;
    check(re::pressed(before, now) == re::kPadY, "only what went down, not what is held or let go");
    check(re::pressed(now, now) == 0, "held: nothing");
}

#ifdef _WIN32
RE_TEST(gamepad_xinput) {
    _putenv_s("ANVIL_BACKGROUND", "1");
    check(!re::win32::read_gamepad(0).present, "background mode reads no pad");
    _putenv_s("ANVIL_BACKGROUND", "");
    int no_window = 0;
    check(!re::win32::read_gamepad(0, &no_window).present, "without the focus no pad");
    check(!re::win32::read_gamepad(-1).present && !re::win32::read_gamepad(4).present, "seats that do not exist");
    // with or without a pad and XInput: no crash, and twice for the pause of an empty seat
    for (int i = 0; i < 2; i++) {
        for (int seat = 0; seat < 4; seat++) re::win32::read_gamepad(seat);
    }
}
#endif

#ifdef ANVIL_TEST_SDL
namespace {

int attach_pad() {
    const int device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX,
                                                 SDL_CONTROLLER_BUTTON_MAX, 0);
    check(device >= 0, "a virtual controller");
    return SDL_JoystickGetDeviceInstanceID(device);
}

void detach_pad(SDL_JoystickID id) {
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_JoystickGetDeviceInstanceID(i) == id) {
            SDL_JoystickDetachVirtual(i);
            return;
        }
    }
}

void pump(re::sdl::Gamepads& pads) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) pads.handle_event(&e);
}

}  // namespace

RE_TEST(gamepad_sdl) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");  // there is no window with the focus
    re::sdl::Gamepads pads;
    pump(pads);
    if (pads.read(0).present) {
        std::printf("gamepad_sdl: a real pad is connected, seats not checked\n");
        return;
    }
    check(!pads.read(1).present && !pads.read(-1).present && !pads.read(2).present, "no pad");

    const SDL_JoystickID one = attach_pad();
    pump(pads);
    SDL_Joystick* const joystick = SDL_JoystickFromInstanceID(one);  // opened by pads
    check(joystick != nullptr, "the pad is seated");
    SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);  // a trigger at rest
    SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 32767);
    SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_LEFTX, -32768);
    SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_LEFTY, 32767);
    SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_RIGHTY, -32768);
    SDL_JoystickSetVirtualButton(joystick, SDL_CONTROLLER_BUTTON_Y, 1);
    SDL_JoystickSetVirtualButton(joystick, SDL_CONTROLLER_BUTTON_START, 1);
    pump(pads);
    const re::GamepadState s = pads.read(0);
    check(s.present && !pads.read(1).present, "plugged in later: the first seat");
    check(s.buttons == (re::kPadY | re::kPadStart), "the buttons as XInput numbers them");
    check(s.left_trigger == 0 && s.right_trigger == 255, "triggers from 0 to 255");
    check(s.left_x == -32768 && s.left_y == -32767 && s.right_y == 32767, "up is positive");

    const SDL_JoystickID two = attach_pad();
    pump(pads);
    check(pads.read(1).present, "the second seat");
    detach_pad(one);
    pump(pads);
    check(!pads.read(0).present && pads.read(1).present, "a pad keeps its seat");
    const SDL_JoystickID three = attach_pad();
    pump(pads);
    check(pads.read(0).present, "the free seat is taken again");
    const SDL_JoystickID four = attach_pad();
    pump(pads);
    detach_pad(two);
    pump(pads);
    check(pads.read(1).present, "a pad that had no seat moves in");
    detach_pad(three);
    detach_pad(four);
    pump(pads);
    check(!pads.read(0).present && !pads.read(1).present, "all pulled");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
}
#endif
