// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Game pads through SDL_GameController. SDL passes pad input only while a window of the program has the focus, so a run
// in the background gets none.
#pragma once
#include "re/gamepad.h"

struct _SDL_GameController;  // NOLINT(bugprone-reserved-identifier): the name SDL2 gives it

namespace re::sdl {

// The pads on fixed seats: a pad takes the first free one and keeps it until it is pulled. Hand in every SDL event,
// e.g. from Window::set_event_hook; read() gives the state of the last time the events were pumped.
class Gamepads {
public:
    static constexpr int kSeats = 2;

    Gamepads();
    ~Gamepads();
    Gamepads(const Gamepads&) = delete;
    Gamepads& operator=(const Gamepads&) = delete;

    void handle_event(const void* sdl_event);  // SDL_Event, pads can be plugged in and pulled at any time
    GamepadState read(int seat) const;

private:
    void seat_pads();

    _SDL_GameController* pads_[kSeats] = {};
    bool started_ = false;
};

}  // namespace re::sdl
