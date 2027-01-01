// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "re/window_types.h"

namespace re {

struct WindowPlacement {
    Rect bounds;  // normal (restored) bounds in desktop coordinates
    int dpi = 96;
    bool maximized = false;
    bool position_only = false;  // no previously remembered Automatic size
};

struct WindowScreen {
    Rect work;
    int dpi = 96;
};

// Screens are listed with the primary first. Restore to the work area with the largest overlap, or center on the
// primary if none overlaps. A nonempty explicit_size supplies the dimensions in current desktop units.
// fallback_size is used when the file contains only a position and the game is starting in Automatic.
WindowPlacement restore_window_placement(WindowPlacement saved, const std::vector<WindowScreen>& screens,
                                         Rect explicit_size = {}, Rect fallback_size = {});

// Stores the game window in its own INI section. The file may contain other settings. Use a separate file if the
// game holds an in-memory copy of its settings and rewrites that copy on exit.
class WindowPlacementFile {
public:
    WindowPlacementFile(const char* path, bool enabled);

    bool enabled() const { return !path_.empty(); }
    std::optional<WindowPlacement> saved() const;
    // A fixed choice updates only the position, preserving the previous Automatic size and maximized state.
    void remember(WindowPlacement placement, WindowMode mode, bool fixed_size = false);
    bool save() const noexcept;

private:
    std::string path_;
    std::optional<WindowPlacement> last_windowed_;
    std::optional<WindowPlacement> last_automatic_;
};

}  // namespace re
