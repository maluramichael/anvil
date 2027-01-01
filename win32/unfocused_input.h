// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <initializer_list>

#include "re/vk.h"

namespace re::win32::detail {

template <typename KeyDown>
bool unfocused_key_down(bool enabled, int vk, std::initializer_list<int> foreground_only, KeyDown down) {
    if (!enabled || vk < kVkBack || vk >= 0xff || vk == kVkEscape ||
        std::find(foreground_only.begin(), foreground_only.end(), vk) != foreground_only.end())
        return false;
    if (!down(vk)) return false;
    if (vk == kVkReturn) return !down(kVkMenu);
    if (vk == kVkMenu) return !down(kVkReturn);
    return true;
}

}  // namespace re::win32::detail
