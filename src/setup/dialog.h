// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Private to anvil: the windows that choose a path, and the controls of the setup window that only some games need.
#pragma once
#include <windows.h>

#include <cstddef>
#include <string>

#include "re/setup.h"
#include "resource.h"

namespace re::setup::detail {

// "" if the player cancels.
std::string browse_folder(HWND owner, const std::string& title);
std::string browse_file(HWND owner, const std::string& title, const std::string& filter);

inline int option_id(size_t index) {
    return IDC_OPTION + static_cast<int>(index);
}
// A list for each option below the install folder, what follows moves down. choice has a value for each of them.
void add_options(HWND window, const Spec& spec, const Choice& choice);
void read_options(HWND window, const Spec& spec, Choice* choice);
// Hidden, from 0 to 100, above the buttons.
void add_progress_bar(HWND window, const Spec& spec);

}  // namespace re::setup::detail
