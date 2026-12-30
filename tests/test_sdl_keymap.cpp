// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// SDL keys to the virtual-key codes a game indexes held keys with (re/sdl/keymap.h). A wrong row would otherwise only
// show up in the game.
#include <SDL.h>

#include "re/sdl/keymap.h"
#include "re/test.h"
#include "re/vk.h"

using re::sdl::vk_from_key;
using re::test::check;

RE_TEST(sdl_keymap_to_virtual_key) {
    check(vk_from_key(SDLK_w) == 'W' && vk_from_key(SDLK_a) == 'A' && vk_from_key(SDLK_z) == 'Z',
          "letters are ASCII upper case");
    check(vk_from_key(SDLK_0) == '0' && vk_from_key(SDLK_9) == '9', "digits are ASCII");
    check(vk_from_key(SDLK_RETURN) == re::kVkReturn && vk_from_key(SDLK_KP_ENTER) == re::kVkReturn, "Enter");
    check(vk_from_key(SDLK_ESCAPE) == re::kVkEscape && vk_from_key(SDLK_TAB) == re::kVkTab &&
              vk_from_key(SDLK_SPACE) == re::kVkSpace,
          "Esc, Tab, Space");
    check(vk_from_key(SDLK_BACKSPACE) == re::kVkBack, "Backspace");
    check(vk_from_key(SDLK_LEFT) == re::kVkLeft && vk_from_key(SDLK_UP) == re::kVkUp &&
              vk_from_key(SDLK_RIGHT) == re::kVkRight && vk_from_key(SDLK_DOWN) == re::kVkDown,
          "arrows");
    check(vk_from_key(SDLK_PAGEUP) == re::kVkPrior && vk_from_key(SDLK_PAGEDOWN) == re::kVkNext, "Page Up and Down");
    check(vk_from_key(SDLK_HOME) == re::kVkHome && vk_from_key(SDLK_END) == re::kVkEnd &&
              vk_from_key(SDLK_INSERT) == re::kVkInsert && vk_from_key(SDLK_DELETE) == re::kVkDelete,
          "Home, End, Insert, Delete");
    check(vk_from_key(SDLK_LSHIFT) == re::kVkShift && vk_from_key(SDLK_RSHIFT) == re::kVkShift &&
              vk_from_key(SDLK_LCTRL) == re::kVkControl && vk_from_key(SDLK_RALT) == re::kVkMenu,
          "Shift, Ctrl, Alt left and right");
    check(
        vk_from_key(SDLK_F1) == re::kVkF1 && vk_from_key(SDLK_F10) == re::kVkF10 && vk_from_key(SDLK_F12) == re::kVkF12,
        "function keys");
    check(vk_from_key(SDLK_COMMA) == re::kVkOemComma && vk_from_key(SDLK_MINUS) == re::kVkOemMinus &&
              vk_from_key(SDLK_PERIOD) == re::kVkOemPeriod && vk_from_key(SDLK_QUOTE) == re::kVkOem7,
          "punctuation");
    check(vk_from_key(SDLK_EQUALS) == re::kVkOemPlus && vk_from_key(SDLK_PLUS) == re::kVkOemPlus,
          "the + key of the main keyboard, US and German layout");
    check(vk_from_key(SDLK_KP_PLUS) == re::kVkAdd && vk_from_key(SDLK_KP_MINUS) == re::kVkSubtract,
          "+ and - of the number pad");
    check(vk_from_key(SDLK_KP_0) == re::kVkNumpad0 && vk_from_key(SDLK_KP_9) == re::kVkNumpad9 &&
              vk_from_key(SDLK_KP_DIVIDE) == re::kVkDivide && vk_from_key(SDLK_KP_PERIOD) == re::kVkDecimal,
          "number pad");
    check(vk_from_key(SDLK_F13) == re::kVkF13 && vk_from_key(SDLK_F24) == re::kVkF24, "F13 to F24");
    check(vk_from_key(SDLK_CAPSLOCK) == re::kVkCapital && vk_from_key(SDLK_PAUSE) == re::kVkPause, "Caps Lock, Pause");
    check(vk_from_key(SDLK_NUMLOCKCLEAR) == 0 && vk_from_key(SDLK_LGUI) == 0, "unknown key gives 0");
}
