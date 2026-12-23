// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Everything a game's launcher needs beside its own class and theme.
#include "lantern.h"

#ifdef _WIN32
#include <windows.h>
#include <cstdlib>
#endif

namespace {

int launcher_main(int argc, char** argv) {
    re::launcher::ui::BoxView view(lantern::theme());
    lantern::add_controls(view);
    lantern::Lantern launcher(lantern::info(), view);
    return re::launcher::ui::run(launcher, view, argc, argv);
}

}  // namespace

#ifdef _WIN32
// A window program: no console opens beside the launcher.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return launcher_main(__argc, __argv);
}
#else
int main(int argc, char** argv) {
    return launcher_main(argc, argv);
}
#endif
