// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// A setup program without a window for test_setup.cpp: <test root> installs, the command of the Apps entry uninstalls.
#include <cstdio>
#include <string>
#include <vector>

#include "re/os.h"
#include "re/setup.h"

int main() {
    using namespace re::setup;
    const std::vector<std::string> args = re::command_line();
    std::string root;
    bool remove = false;
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "/uninstall") remove = true;
        if (args[i] == "/testroot" && i + 1 < args.size()) root = args[++i];
    }
    if (root.empty()) return 2;  // never into the real profile

    Spec spec;
    spec.name = "anvil-own-copy";
    spec.display_name = "anvil test";
    spec.launcher = "launcher.exe";
    spec.uninstaller = "anvil-own-copy-setup.exe";
    spec.files = {{1, "launcher.exe"}};
    spec.links = {{"anvil test", "launcher.exe", "", false}};
    const Places places = places_for(spec, "", root);
    std::string error;
    bool own_copy_left = false;
    const bool ok = remove ? uninstall(spec, places, &own_copy_left, &error)
                           : install(spec, places, {}, [](int) { return Blob{"program", 7}; }, &error);
    if (!ok) std::printf("%s\n", error.c_str());
    if (own_copy_left) remove_own_copy(places);
    return ok ? 0 : 1;
}
