// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What a game changes about the look of its launcher: pictures, colours and a few words. Everything else (fonts, sizes,
// spacing, controls and their states, place of Play, names and order of the pages, keys, motion) is the same for all.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "re/launcher/canvas.h"

namespace re {
namespace launcher {
namespace ui {

struct Theme {
    Color dark = rgb(0x17202B);     // spine, dark parts of the object pictures
    Color light = rgb(0xFFFFFF);    // strip at the foot of the front, text on the spine
    Color main = rgb(0x3DB7E8);     // current tab, number of a mod, object pictures
    Color on_main = rgb(0x10202C);  // text on main
    Color hot = rgb(0xFFD02E);      // control under the pointer, focus on a dark table
    Color table = rgb(0x17202B);    // the area behind the box
    Color play = rgb(0xE8352C);     // the Play star
    Color on_play = rgb(0xFFFFFF);  // and its text

    Picture title;      // front of the box: also works cropped to portrait, nothing important bottom right
    Picture lettering;  // the name of the game, transparent background; empty: the name is set in type
    Picture icon;       // spine and window
    float title_focus_x = 0.5f, title_focus_y = 0.5f;  // the part of the title picture that stays when cropped

    std::string name;                                // spine, empty: the title of the launcher
    std::string version;                             // strip at the foot of the front, empty: "Launcher <version>"
    std::string folder_hint;                         // below the game folder: what to choose
    std::map<std::string, std::string> piece_lines;  // the short line on a piece, by page id
};

// Pairs of the theme that are too hard to read: text needs 4.5 to 1, Play and the focus ring on the table 3 to 1.
std::vector<std::string> theme_problems(const Theme& theme);

}  // namespace ui
}  // namespace launcher
}  // namespace re
