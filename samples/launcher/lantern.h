// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The sample launcher of the invented game "Lantern Harbor": the template for a game's launcher and the thing the
// picture tests draw. It uses every kind of control once. A game copies this folder, keeps what it needs and replaces
// the names, the theme and the hooks. See docs/launcher.md.
#pragma once
#include "re/launcher/box_view.h"

namespace lantern {

re::launcher::Info info();
// Title picture, lettering, icon and colours: all a game changes about the look.
re::launcher::ui::Theme theme();
// The one control the game draws itself: the colour of the lamp as three swatches.
void add_controls(re::launcher::ui::BoxView& view);

class Lantern : public re::launcher::Launcher {
public:
    using Launcher::Launcher;

    int step_ms = 120;  // pace of the long action, tests set 0

    void finished(const std::string& id) override;

protected:
    void declare() override;
    re::launcher::FolderState check_folder(const std::string& folder) override;
    void loaded() override;
    void changed(const std::string& id) override;
    void pressed(const std::string& id, re::launcher::Progress& progress) override;

private:
    std::string report_;  // written by the thread of the long action, read in finished()
};

}  // namespace lantern
