// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The launcher controls of the performance display (re/perf.h), the same in every game.
#pragma once
#include <string>

#include "re/launcher/model.h"
#include "re/perf.h"

namespace re::launcher {

// Call from declare(). ini and section are where the game reads performance_display and performance_corner.
inline void add_performance_display(Model& model, const std::string& page, const std::string& ini,
                                    const std::string& section) {
    using namespace re::perf;
    model.add(page, Kind::Choice, kLevelKey, "Performance display")
        .with_choices({{kLevelNames[0], "Off"}, {kLevelNames[1], "Small"}, {kLevelNames[2], "Detailed"}})
        .with_default(kLevelNames[static_cast<int>(kDefaultLevel)])
        .with_help("Frames per second and latency. Ctrl+F11 switches it in the game.")
        .stored(ini, section, kLevelKey);
    model.add(page, Kind::Choice, kCornerKey, "Corner of the display")
        .with_choices({{kCornerNames[0], "Top left"},
                       {kCornerNames[1], "Top right"},
                       {kCornerNames[2], "Bottom left"},
                       {kCornerNames[3], "Bottom right"}})
        .with_default(kCornerNames[static_cast<int>(kDefaultCorner)])
        .stored(ini, section, kCornerKey)
        .disabled_when([](const Model& m) {
            return m.value(kLevelKey) == kLevelNames[0] ? std::string("The display is off") : std::string();
        });
}

}  // namespace re::launcher
