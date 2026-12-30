// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/launcher/standard.h"

#include <algorithm>
#include <stdexcept>

namespace re::launcher {

const std::vector<KnownPage>& known_pages() {
    static const std::vector<KnownPage> pages = {{"game", "Game", "How it plays", 0, true},
                                                 {"settings", "Settings", "All settings", 1, true},
                                                 {"picture", "Picture", "Window, size, detail", 2, true},
                                                 {"sound", "Sound", "Volumes", 3, true},
                                                 {"controls", "Controls", "Every key", 4, true},
                                                 {"online", "Online", "Play with others", 5, true},
                                                 {"mods", "Mods", "Load order", 8, true},
                                                 {"cheats", "Cheats", "Testing and cheating", 9, true},
                                                 {"workshop", "Workshop", "Tests, for one start", 10, false}};
    return pages;
}

const KnownPage* known_page(const std::string& id) {
    for (const KnownPage& page : known_pages())
        if (id == page.id) return &page;
    return nullptr;
}

Page& add_standard_page(Model& model, const std::string& id) {
    const KnownPage* page = known_page(id);
    if (!page) throw std::logic_error("add_standard_page: \"" + id + "\" is not a standard page");
    return model.add_page(page->id, page->title, !page->players);
}

namespace {

// What is wrong with one page: whether it belongs into the launcher at all and how it is named.
void check_page(const Page& page, const std::vector<std::string>& own_pages, std::vector<std::string>* out) {
    const bool own = std::find(own_pages.begin(), own_pages.end(), page.id) != own_pages.end();
    if (!own && (page.id == "cheats" || page.id == "workshop"))
        out->push_back("A launcher for players has no page \"" + page.id + "\".");
    const KnownPage* known = known_page(page.id);
    if (!known && !own) out->push_back("The page \"" + page.id + "\" is not a standard page.");
    if (known && page.title != known->title)
        out->push_back("The page \"" + page.id + "\" has the title \"" + page.title + "\", the standard one is \"" +
                       known->title + "\".");
}

void check_order(const std::vector<Page>& pages, std::vector<std::string>* out) {
    const KnownPage* previous = nullptr;
    for (const Page& page : pages) {
        const KnownPage* known = known_page(page.id);
        if (!known) continue;
        if (previous && known->rank < previous->rank)
            out->push_back("The page \"" + page.id + "\" is declared after \"" + previous->id + "\", it comes before.");
        previous = known;
    }
}

bool has_page(const std::vector<Page>& pages, const std::string& id) {
    return std::any_of(pages.begin(), pages.end(), [&](const Page& p) { return p.id == id; });
}

}  // namespace

std::vector<std::string> standard_problems(const Model& model, const std::vector<std::string>& own_pages) {
    std::vector<std::string> out;
    const std::vector<Page>& pages = model.pages();
    for (const Page& page : pages) check_page(page, own_pages, &out);
    check_order(pages, &out);
    if (has_page(pages, "settings") &&
        (has_page(pages, "picture") || has_page(pages, "sound") || has_page(pages, "controls")))
        out.push_back("The page \"settings\" stands in place of \"picture\", \"sound\" and \"controls\", not beside.");
    const Control* cheats = model.find("cheats");
    if (cheats && cheats->page != "game") out.push_back("The control \"cheats\" belongs on the page \"game\".");
    return out;
}

}  // namespace re::launcher
