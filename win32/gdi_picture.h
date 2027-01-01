// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Internal to anvil::win32: the picture of a game on a device context with GDI, which every Windows has.
#pragma once
#include <windows.h>

#include <cstdint>
#include <vector>

namespace re::perf {
struct Image;
}

namespace re::win32 {

// 0xAARRGGBB, alpha is ignored, rows width * 4 bytes apart, the first one on top.
struct Picture {
    const std::uint32_t* pixels = nullptr;
    int width = 0, height = 0;
};

// The area the picture is shown in and how (re/viewport.h).
struct View {
    int width = 0, height = 0;
    bool integer = true;       // enlarge by whole factors
    bool blur_borders = true;  // otherwise black
    int zoom = 0;
};

// Covers the whole view: picture, borders and panel (nullptr: none), each pixel once, so nothing flickers. backdrop is
// memory for the blurred borders that the caller keeps between two pictures.
void draw_picture(HDC dc, const Picture& picture, const View& view, const re::perf::Image* panel,
                  std::vector<std::uint32_t>& backdrop);

}  // namespace re::win32
