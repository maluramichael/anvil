// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What a game changes about the look of its launcher: pictures, colours and a few words. Everything else (fonts, sizes,
// spacing, controls and their states, place of Play, names and order of the pages, keys, motion) is the same for all.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "re/launcher/canvas.h"

namespace re::launcher::ui {

struct Theme {
    Color dark = rgb(0x17202B);     // spine without a picture, dark parts of the object pictures
    Color light = rgb(0xFFFFFF);    // text on a dark table
    Color main = rgb(0x3DB7E8);     // current tab, number of a mod, object pictures
    Color on_main = rgb(0x10202C);  // text on main
    Color hot = rgb(0xFFD02E);      // control under the pointer, focus on a dark table
    Color table = rgb(0x17202B);    // the area beside the picture
    Color play = rgb(0xE8352C);     // the Play star
    Color on_play = rgb(0xFFFFFF);  // and its text

    Picture title;      // left side of the main view, portrait 640 x 740 (better twice that): nothing important in the
                        // top fifth (lettering) and bottom right (Play)
    Picture lettering;  // the name of the game, transparent background; empty: the name is set in type
    Picture spine;      // the name in one line for the spine, transparent; empty: lettering
    Picture icon;       // window
    float title_focus_x = 0.5f, title_focus_y = 0.5f;  // the part of the title picture that stays when cropped

    std::string name;                                // empty: the title of the launcher
    std::string version;                             // foot of the picture, empty: "Launcher <version>"
    std::string folder_hint;                         // below the game folder: what to choose
    std::map<std::string, std::string> piece_lines;  // the short line on a piece, by page id
};

// Pairs of the theme that are too hard to read: text needs 4.5 to 1, Play and the focus ring on the table 3 to 1.
std::vector<std::string> theme_problems(const Theme& theme);

}  // namespace re::launcher::ui
