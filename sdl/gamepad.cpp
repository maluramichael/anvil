// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/sdl/gamepad.h"

#include <SDL.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <utility>

#include "re/log.h"

namespace re::sdl {

namespace {

constexpr std::pair<SDL_GameControllerButton, GamepadButton> kButtons[] = {
    {SDL_CONTROLLER_BUTTON_DPAD_UP, kPadUp},
    {SDL_CONTROLLER_BUTTON_DPAD_DOWN, kPadDown},
    {SDL_CONTROLLER_BUTTON_DPAD_LEFT, kPadLeft},
    {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kPadRight},
    {SDL_CONTROLLER_BUTTON_START, kPadStart},
    {SDL_CONTROLLER_BUTTON_BACK, kPadBack},
    {SDL_CONTROLLER_BUTTON_LEFTSTICK, kPadLeftThumb},
    {SDL_CONTROLLER_BUTTON_RIGHTSTICK, kPadRightThumb},
    {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kPadLeftShoulder},
    {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kPadRightShoulder},
    {SDL_CONTROLLER_BUTTON_A, kPadA},
    {SDL_CONTROLLER_BUTTON_B, kPadB},
    {SDL_CONTROLLER_BUTTON_X, kPadX},
    {SDL_CONTROLLER_BUTTON_Y, kPadY},
};

// SDL has triggers 0..32767 and sticks positive downwards.
std::uint8_t trigger(SDL_GameController* pad, SDL_GameControllerAxis axis) {
    return static_cast<std::uint8_t>(std::max<int>(SDL_GameControllerGetAxis(pad, axis), 0) * 255 / 32767);
}

std::int16_t stick_y(SDL_GameController* pad, SDL_GameControllerAxis axis) {
    return static_cast<std::int16_t>(std::min(-SDL_GameControllerGetAxis(pad, axis), 32767));
}

SDL_JoystickID instance_of(SDL_GameController* pad) {
    return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad));
}

}  // namespace

Gamepads::Gamepads() {
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        re::log_line("no game pads: %s", SDL_GetError());
        return;
    }
    started_ = true;
    seat_pads();
}

Gamepads::~Gamepads() {
    for (SDL_GameController* pad : pads_) {
        if (pad) SDL_GameControllerClose(pad);
    }
    if (started_) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
}

// Every connected pad without a seat takes the first free one.
void Gamepads::seat_pads() {
    for (int device = 0; device < SDL_NumJoysticks(); ++device) {
        if (!SDL_IsGameController(device)) continue;
        const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(device);
        const bool seated = std::any_of(std::begin(pads_), std::end(pads_),
                                        [id](SDL_GameController* pad) { return pad && instance_of(pad) == id; });
        auto* const seat = std::find(std::begin(pads_), std::end(pads_), nullptr);
        if (seated || seat == std::end(pads_)) continue;
        *seat = SDL_GameControllerOpen(device);
        const int number = static_cast<int>(seat - std::begin(pads_)) + 1;
        if (!*seat) {
            re::log_line("game pad %d: %s", number, SDL_GetError());
            continue;
        }
        const char* name = SDL_GameControllerName(*seat);
        re::log_line("game pad %d: %s", number, name ? name : "without a name");
    }
}

void Gamepads::handle_event(const void* sdl_event) {
    const SDL_Event& e = *static_cast<const SDL_Event*>(sdl_event);
    if (!started_) return;
    if (e.type == SDL_CONTROLLERDEVICEREMOVED) {
        for (SDL_GameController*& pad : pads_) {
            if (pad && instance_of(pad) == e.cdevice.which) {
                SDL_GameControllerClose(pad);
                pad = nullptr;
            }
        }
    }
    // after a removal a pad that had no seat moves in
    if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) seat_pads();
}

GamepadState Gamepads::read(int seat) const {
    if (seat < 0 || seat >= kSeats || !pads_[seat] || !SDL_GameControllerGetAttached(pads_[seat])) return {};
    SDL_GameController* const pad = pads_[seat];
    GamepadState state;
    state.present = true;
    for (const auto& [button, bit] : kButtons) {
        if (SDL_GameControllerGetButton(pad, button)) state.buttons |= bit;
    }
    state.left_trigger = trigger(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    state.right_trigger = trigger(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    state.left_x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    state.left_y = stick_y(pad, SDL_CONTROLLER_AXIS_LEFTY);
    state.right_x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX);
    state.right_y = stick_y(pad, SDL_CONTROLLER_AXIS_RIGHTY);
    return state;
}

}  // namespace re::sdl
