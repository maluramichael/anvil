// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// SDL key (SDL_Keycode, layout dependent like the virtual keys on Windows) to the re::Vk value a game uses for held
// keys (re/vk.h). Letters and digits are their ASCII codes. 0: key without a counterpart (ignore it).
#pragma once

namespace re {
namespace sdl {

int vk_from_key(int sdl_keycode);

}  // namespace sdl
}  // namespace re
