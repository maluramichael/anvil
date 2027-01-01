// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The standard pages of a launcher and the settings every game has: their names, order, keys and values, and checks for
// a game's test. See docs/launcher.md.
#pragma once
#include <string>
#include <vector>

#include "re/launcher/model.h"
#include "re/settings_keys.h"

namespace re::launcher {

struct KnownPage {
    const char* id;
    const char* title;
    const char* line;  // the short line below the title on a piece of the main view
    int rank;          // place in the order of the pages
    bool players;      // false: the workshop, a page for developers
};

const std::vector<KnownPage>& known_pages();
const KnownPage* known_page(const std::string& id);  // nullptr for an id outside the table

// Model::add_page with the title and the developer flag of the table. Throws std::logic_error for an unknown id.
Page& add_standard_page(Model& model, const std::string& id);

// One English sentence per finding, none if the pages follow the standard. own_pages: ids of pages the game has for a
// reason (a second player). The list of rules is final: a later version never reports more here, a new check is a
// function of its own.
std::vector<std::string> standard_problems(const Model& model, const std::vector<std::string>& own_pages = {});

// The shared settings. Each function adds one control: its id is the key (the size: kWindowSizeId), its key, values and
// label are the same in every game (re/settings_keys.h). ini and section say where the game stores it, the last
// parameter is the default of the game. Declare the page first: a launcher with the single page "settings" gets the
// controls of "picture", "sound" and "controls" there. A name the game used before is added with Control::formerly.
inline constexpr const char* kWindowSizeId = "window_size";

// exclusive: the game also has a full screen that switches the mode of the screen.
Control& add_window_mode(Model& model, const std::string& ini, const std::string& section, bool exclusive,
                         const std::string& initial = settings::kWindowDefault);
Control& add_window_size(Model& model, const std::string& ini, const std::string& section,
                         int width = settings::kWidthDefault, int height = settings::kHeightDefault);
Control& add_integer_scale(Model& model, const std::string& ini, const std::string& section,
                           bool initial = settings::kIntegerScaleDefault);
Control& add_zoom(Model& model, const std::string& ini, const std::string& section);
Control& add_borders(Model& model, const std::string& ini, const std::string& section,
                     const std::string& initial = settings::kBordersDefault);
// values: what the game can draw with, in its order. initial "": the first of them. Throws std::logic_error if there is
// none or one is not in lower case.
Control& add_renderer(Model& model, const std::string& ini, const std::string& section,
                      const std::vector<std::string>& values, const std::string& initial = {});
Control& add_vsync(Model& model, const std::string& ini, const std::string& section,
                   bool initial = settings::kVsyncDefault);
Control& add_volume(Model& model, const std::string& ini, const std::string& section, settings::Volume channel,
                    int initial = settings::kVolumeDefault);
Control& add_skip_intro(Model& model, const std::string& ini, const std::string& section,
                        bool initial = settings::kSkipIntroDefault);
Control& add_cheats(Model& model, const std::string& ini, const std::string& section,
                    bool initial = settings::kCheatsDefault);
Control& add_menu_key(Model& model, const std::string& ini, const std::string& section,
                      const std::string& initial = settings::kMenuKeyDefault);
// Only adds a Controls checkbox when the game's window backend supports it.
void add_unfocused_input(Model& model, const std::string& ini, const std::string& section, bool supported);
// Launcher::close_after_play reads this control.
Control& add_close_on_play(Model& model, const std::string& ini, const std::string& section,
                           bool initial = settings::kCloseOnPlayDefault);

// One English sentence per finding: a control with the id of a shared setting that is stored under another key or has
// other values, and a control stored under an old spelling (settings::standard_name_for). A control that is not stored
// has no key to compare. own_keys: ini keys the game keeps on purpose, the settings of the original; a control stored
// under one of them is not looked at.
std::vector<std::string> setting_problems(const Model& model, const std::vector<std::string>& own_keys = {});

}  // namespace re::launcher
