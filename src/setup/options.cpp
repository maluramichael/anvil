// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What the command line asks for and which game folder is meant. Nothing in here asks Windows.
#include <string>
#include <vector>

#include "parts.h"
#include "re/file.h"
#include "re/setup.h"
#include "re/strings.h"

namespace re::setup::detail {
namespace {

bool is_switch(const std::string& arg, const std::string& name) {
    return arg.size() == name.size() && (arg[0] == '/' || arg[0] == '-') && iequals(arg.substr(1), name.substr(1));
}

// In "C:\My Games\" the last backslash keeps the quote, which then arrives as part of the path.
std::string folder_value(std::string value) {
    while (!value.empty() && value.back() == '"') value.pop_back();
    return clean_folder(trim(value));
}

}  // namespace

Options parse_options(const std::vector<std::string>& args, const std::vector<std::string>& extra_switches) {
    Options out;
    const struct {
        const char* name;
        bool* target;
    } flags[] = {{"/S", &out.silent},           {"/uninstall", &out.uninstall},   {"/desktop", &out.choice.desktop},
                 {"/force", &out.choice.force}, {"/background", &out.background}, {"/quit", &out.quit}};
    const struct {
        const char* name;
        std::string* target;
    } folders[] = {{"/game", &out.choice.game}, {"/dir", &out.dir}, {"/testroot", &out.test_root}};

    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        const std::string value = i + 1 < args.size() ? args[i + 1] : "";
        bool known = false, takes_value = false;
        for (const auto& flag : flags)
            if (is_switch(arg, flag.name)) known = *flag.target = true;
        for (const auto& folder : folders) {
            if (!is_switch(arg, folder.name)) continue;
            *folder.target = folder_value(value);
            takes_value = true;
        }
        for (const std::string& name : extra_switches) {
            if (!is_switch(arg, name)) continue;
            out.choice.extra[name] = value;
            takes_value = true;
        }
        if (is_switch(arg, "/shot")) {
            out.shot = value;
            takes_value = true;
        }
        if (takes_value && value.empty()) out.without_value = arg;
        if (takes_value)
            ++i;
        else if (!known)
            out.ignored.push_back(arg);
    }
    out.background = out.background || out.quit || !out.shot.empty();
    return out;
}

GameCheck check_game(const Spec& spec, const std::string& game) {
    // A check that joins a file name to "" or to "Games" would look into the current folder.
    if (!full_path(game)) return {GameState::Missing, "Choose the folder of the game."};
    if (spec.check) return spec.check(game);
    return {dir_exists(game) ? GameState::Known : GameState::Missing, ""};
}

std::string find_game(const Spec& spec, const std::string& last) {
    const auto has_game = [&](const std::string& dir) { return check_game(spec, dir).state != GameState::Missing; };
    if (has_game(last) || !spec.likely_folders) return last;
    for (const std::string& likely : spec.likely_folders()) {
        const std::string dir = clean_folder(likely);
        if (has_game(dir)) return dir;
    }
    return last;
}

}  // namespace re::setup::detail
