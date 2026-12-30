// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The standard pages of a launcher: their names and order, and a check for a game's test. See docs/launcher.md.
#pragma once
#include <string>
#include <vector>

#include "re/launcher/model.h"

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

}  // namespace re::launcher
