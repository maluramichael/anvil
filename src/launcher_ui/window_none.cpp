// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Linux and macOS without ANVIL_SDL: the view draws and the test switches work, a window needs SDL.
#include "re/launcher/box_view.h"
#include "re/log.h"

namespace re::launcher::ui {

int run_window(Launcher& launcher, BoxView&, WindowSize&) {
    re::log_line("%s: built without a window (ANVIL_SDL=OFF)", launcher.info.id.c_str());
    return 1;
}

}  // namespace re::launcher::ui
