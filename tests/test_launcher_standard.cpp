// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The standard pages of a launcher and the check a game runs on its own.
#include <stdexcept>
#include <string>
#include <vector>

#include "lantern.h"
#include "re/launcher/standard.h"
#include "re/test.h"

using re::test::check;
using namespace re::launcher;

namespace {

// Gives the model of the sample launcher without a window and without files.
struct SampleModel : lantern::Lantern {
    using Lantern::declare;
    using Lantern::Lantern;
};

struct NoView : View {
    void refresh() override {}
    void show(const std::string&, const std::string&) override {}
    void message(Severity, const std::string&) override {}
    int ask(const std::string&, const std::vector<std::string>&, int fallback) override { return fallback; }
    std::string pick(PathKind, const std::string&, const std::string&, const std::string&) override { return {}; }
    bool screenshot(const std::string&) override { return true; }
    void close() override {}
};

// Exactly one finding, and it names `what`.
void one(const Model& model, const std::string& what, const std::vector<std::string>& own = {}) {
    const std::vector<std::string> found = standard_problems(model, own);
    std::string all;
    for (const std::string& f : found) all += " | " + f;
    check(found.size() == 1 && found[0].find(what) != std::string::npos, what + ":" + all);
}

}  // namespace

RE_TEST(launcher_standard_sample) {
    NoView view;
    SampleModel sample(lantern::info(), view);
    sample.declare();
    check(standard_problems(sample.model, {"workshop"}).empty(), "the sample follows the standard");
    one(sample.model, "workshop");
}

RE_TEST(launcher_standard_table) {
    int rank = -1;
    for (const KnownPage& page : known_pages()) {
        check(page.rank > rank, std::string("ranks ascend: ") + page.id);
        rank = page.rank;
        check(known_page(page.id) == &page, std::string("found again: ") + page.id);
    }
    check(!known_page("video"), "an unknown id");
    Model m;
    check(add_standard_page(m, "picture").title == "Picture" && !m.pages()[0].developer, "title and no developer");
    check(add_standard_page(m, "workshop").developer, "the workshop is for developers");
    bool thrown = false;
    try {
        add_standard_page(m, "video");
    } catch (const std::logic_error&) {
        thrown = true;
    }
    check(thrown, "an unknown id throws");
}

RE_TEST(launcher_standard_findings) {
    {
        Model m;
        m.add_page("video", "Video");
        one(m, "not a standard page");
        check(standard_problems(m, {"video"}).empty(), "a page the game has for a reason");
    }
    {
        Model m;
        m.add_page("picture", "Graphics");
        one(m, "has the title");
    }
    {
        Model m;
        add_standard_page(m, "sound");
        m.add_page("player2", "Player 2");
        add_standard_page(m, "picture");
        one(m, "is declared after", {"player2"});
    }
    for (const char* id : {"picture", "sound", "controls"}) {
        Model m;
        add_standard_page(m, "settings");
        add_standard_page(m, id);
        one(m, "stands in place of");
    }
    {
        Model m;
        add_standard_page(m, "game");
        add_standard_page(m, "picture");
        m.add("picture", Kind::Check, "cheats", "Cheats");
        one(m, "control \"cheats\"");
        m.remove("cheats");
        m.add("game", Kind::Check, "cheats", "Cheats");
        check(standard_problems(m).empty(), "cheats on the page Game");
    }
    for (const char* id : {"cheats", "workshop"}) {
        Model m;
        add_standard_page(m, id);
        one(m, "for players");
        check(standard_problems(m, {id}).empty(), "named as own page");
    }
}
