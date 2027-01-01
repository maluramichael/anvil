// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Names of the virtual-key codes (re/vk.h) as the ini files and menus of the games write them, and back. The launcher
// (re/launcher_ui) writes the same names. Unknown is 0 here; re::menu::Hooks::key_code (re/menu.h) wants -1 for "no
// key", so a game that feeds one into the other translates 0 to -1.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace re {

inline constexpr char kNoKey[] = "none";
bool is_no_key(std::string_view text);  // the explicit unbound value, ignoring case and whitespace

// "A", "F10", "Space", "Left", "Num5", "Num*", "MouseLeft", "," (OEM keys have the characters of a US keyboard);
// "" for a code without a name.
const char* key_name(int vk);

// The reverse, without regard to case; 0 if unknown. Also reads "Comma" and a few older spellings ("Esc",
// "LeftMouse", "Quote", ...), and a code as "0x41" or as a plain number from 10 on (one digit is the digit key).
int key_from_name(std::string_view name);

// Several keys for one action: "K,Space". The comma key is "Comma", an unnamed code is "0x..", and no keys is "none".
std::string key_list_text(const std::vector<int>& keys);

// The reverse; "none" gives an empty list and unknown parts are left out.
std::vector<int> keys_from_list(std::string_view text);

}  // namespace re
