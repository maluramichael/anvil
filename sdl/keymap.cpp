// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/sdl/keymap.h"

#include <SDL.h>

#include "re/vk.h"

namespace re::sdl {

int vk_from_key(int key) {
    if (key >= SDLK_a && key <= SDLK_z) return 'A' + (key - SDLK_a);
    if (key >= SDLK_0 && key <= SDLK_9) return '0' + (key - SDLK_0);
    if (key >= SDLK_F1 && key <= SDLK_F12) return kVkF1 + (key - SDLK_F1);
    if (key >= SDLK_F13 && key <= SDLK_F24) return kVkF13 + (key - SDLK_F13);
    if (key >= SDLK_KP_1 && key <= SDLK_KP_9) return kVkNumpad1 + (key - SDLK_KP_1);
    switch (key) {
        case SDLK_BACKSPACE:
            return kVkBack;
        case SDLK_TAB:
            return kVkTab;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            return kVkReturn;
        case SDLK_LSHIFT:
        case SDLK_RSHIFT:
            return kVkShift;
        case SDLK_LCTRL:
        case SDLK_RCTRL:
            return kVkControl;
        case SDLK_LALT:
        case SDLK_RALT:
            return kVkMenu;
        case SDLK_ESCAPE:
            return kVkEscape;
        case SDLK_SPACE:
            return kVkSpace;
        case SDLK_PAGEUP:
            return kVkPrior;
        case SDLK_PAGEDOWN:
            return kVkNext;
        case SDLK_END:
            return kVkEnd;
        case SDLK_HOME:
            return kVkHome;
        case SDLK_LEFT:
            return kVkLeft;
        case SDLK_UP:
            return kVkUp;
        case SDLK_RIGHT:
            return kVkRight;
        case SDLK_DOWN:
            return kVkDown;
        case SDLK_INSERT:
            return kVkInsert;
        case SDLK_DELETE:
            return kVkDelete;
        case SDLK_KP_0:
            return kVkNumpad0;
        case SDLK_PAUSE:
            return kVkPause;
        case SDLK_CAPSLOCK:
            return kVkCapital;
        case SDLK_KP_MULTIPLY:
            return kVkMultiply;
        case SDLK_KP_DIVIDE:
            return kVkDivide;
        case SDLK_KP_PERIOD:
            return kVkDecimal;
        case SDLK_KP_PLUS:
            return kVkAdd;
        case SDLK_KP_MINUS:
            return kVkSubtract;
        case SDLK_SEMICOLON:
            return kVkOem1;
        case SDLK_EQUALS:
        case SDLK_PLUS:
            return kVkOemPlus;  // its own key on German keyboards, VK_OEM_PLUS on Windows too
        case SDLK_COMMA:
            return kVkOemComma;
        case SDLK_MINUS:
            return kVkOemMinus;
        case SDLK_PERIOD:
            return kVkOemPeriod;
        case SDLK_SLASH:
            return kVkOem2;
        case SDLK_BACKQUOTE:
            return kVkOem3;
        case SDLK_LEFTBRACKET:
            return kVkOem4;
        case SDLK_BACKSLASH:
            return kVkOem5;
        case SDLK_RIGHTBRACKET:
            return kVkOem6;
        case SDLK_QUOTE:
            return kVkOem7;
        default:
            return 0;
    }
}

}  // namespace re::sdl
