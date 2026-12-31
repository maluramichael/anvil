// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/sdl/keymap.h"

#include <SDL.h>

#include "re/vk.h"

namespace re::sdl {

namespace {

struct KeyPair {
    int sdl;
    int vk;
};

constexpr KeyPair kKeys[] = {
    {SDLK_BACKSPACE, kVkBack},   {SDLK_TAB, kVkTab},
    {SDLK_RETURN, kVkReturn},    {SDLK_KP_ENTER, kVkReturn},
    {SDLK_LSHIFT, kVkShift},     {SDLK_RSHIFT, kVkShift},
    {SDLK_LCTRL, kVkControl},    {SDLK_RCTRL, kVkControl},
    {SDLK_LALT, kVkMenu},        {SDLK_RALT, kVkMenu},
    {SDLK_ESCAPE, kVkEscape},    {SDLK_SPACE, kVkSpace},
    {SDLK_PAGEUP, kVkPrior},     {SDLK_PAGEDOWN, kVkNext},
    {SDLK_END, kVkEnd},          {SDLK_HOME, kVkHome},
    {SDLK_LEFT, kVkLeft},        {SDLK_UP, kVkUp},
    {SDLK_RIGHT, kVkRight},      {SDLK_DOWN, kVkDown},
    {SDLK_INSERT, kVkInsert},    {SDLK_DELETE, kVkDelete},
    {SDLK_KP_0, kVkNumpad0},     {SDLK_PAUSE, kVkPause},
    {SDLK_CAPSLOCK, kVkCapital}, {SDLK_KP_MULTIPLY, kVkMultiply},
    {SDLK_KP_DIVIDE, kVkDivide}, {SDLK_KP_PERIOD, kVkDecimal},
    {SDLK_KP_PLUS, kVkAdd},      {SDLK_KP_MINUS, kVkSubtract},
    {SDLK_SEMICOLON, kVkOem1},   {SDLK_EQUALS, kVkOemPlus},
    {SDLK_PLUS, kVkOemPlus},  // its own key on German keyboards, VK_OEM_PLUS on Windows too
    {SDLK_COMMA, kVkOemComma},   {SDLK_MINUS, kVkOemMinus},
    {SDLK_PERIOD, kVkOemPeriod}, {SDLK_SLASH, kVkOem2},
    {SDLK_BACKQUOTE, kVkOem3},   {SDLK_LEFTBRACKET, kVkOem4},
    {SDLK_BACKSLASH, kVkOem5},   {SDLK_RIGHTBRACKET, kVkOem6},
    {SDLK_QUOTE, kVkOem7},
};

}  // namespace

int vk_from_key(int key) {
    if (key >= SDLK_a && key <= SDLK_z) return 'A' + (key - SDLK_a);
    if (key >= SDLK_0 && key <= SDLK_9) return '0' + (key - SDLK_0);
    if (key >= SDLK_F1 && key <= SDLK_F12) return kVkF1 + (key - SDLK_F1);
    if (key >= SDLK_F13 && key <= SDLK_F24) return kVkF13 + (key - SDLK_F13);
    if (key >= SDLK_KP_1 && key <= SDLK_KP_9) return kVkNumpad1 + (key - SDLK_KP_1);
    for (const KeyPair& k : kKeys)
        if (k.sdl == key) return k.vk;
    return 0;
}

}  // namespace re::sdl
