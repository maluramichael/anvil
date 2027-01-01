// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The tabs of the F10 menu (re/menu.h) that the games share, the rows that are the same in every game and a check for
// a game's menu test. See docs/launcher.md, "Standard tabs".
#pragma once
#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "re/menu.h"
#include "re/settings_keys.h"

namespace re::menu {

inline constexpr const char* kTabGame = "Game";  // also the language and the intro
inline constexpr const char* kTabPicture = "Picture";
inline constexpr const char* kTabSound = "Sound";
inline constexpr const char* kTabControls = "Controls";
inline constexpr const char* kTabSaves = "Saves";    // only where the game can save at any time
inline constexpr const char* kTabCheats = "Cheats";  // also the teleporter
// The order on screen: a game adds its rows tab by tab in this order.
inline constexpr const char* kStandardTabs[] = {kTabGame, kTabPicture, kTabSound, kTabControls, kTabSaves, kTabCheats};

// The rows below: id and ini key are the names of re/settings_keys.h, the id is also the label key (Hooks::label), the
// section is the choice of the game.

// Tab Picture: window, integer_scale, borders. exclusive: the game also has a full screen that switches the mode of the
// screen.
inline std::vector<Entry> window_entries(const char* section, bool exclusive) {
    // Bounded: a search that only stops at a match reads past the list in the eyes of clang-tidy with Microsoft's STL.
    const auto index_of = [](const auto& names, std::string_view word) {
        return static_cast<int>(std::find(std::begin(names), std::end(names), word) - std::begin(names));
    };
    return {
        {settings::kWindowKey, kTabPicture, Kind::Choice, section, settings::kWindowKey,
         index_of(settings::kWindowValues, settings::kWindowDefault), 0, exclusive ? 2 : 1, 1, settings::kWindowValues},
        {settings::kIntegerScaleKey, kTabPicture, Kind::Toggle, section, settings::kIntegerScaleKey,
         settings::kIntegerScaleDefault},
        {settings::kBordersKey, kTabPicture, Kind::Choice, section, settings::kBordersKey,
         index_of(settings::kBordersValues, settings::kBordersDefault), 0, 1, 1, settings::kBordersValues}};
}

// Tab Picture, for games that bind Hooks::apply_window_size to their window.
inline Entry window_size_entry(const char* section) {
    Entry entry{settings::kWindowSizeId, kTabPicture, Kind::WindowSize, section, settings::kWidthKey};
    entry.title = kWindowSizeLabel;
    entry.help = "Client pixels.\nWindowed mode only.";
    return entry;
}

// Tab Picture. Use Hooks::changed to apply the choice to the next frame and Hooks::label for "zoom" and "auto".
inline Entry zoom_entry(const char* section) {
    return {settings::kZoomKey,     kTabPicture, Kind::Choice,       section, settings::kZoomKey,
            settings::kZoomDefault, 0,           settings::kZoomMax, 1,       settings::kZoomValues};
}

// Tab Sound: one number from 0 to 100 per channel, in the order given: "master", "music", "sfx", "voice". Throws
// std::logic_error for another word.
inline std::vector<Entry> volume_entries(const char* section, std::initializer_list<const char*> channels) {
    std::vector<Entry> entries;
    for (const char* channel : channels) {
        const std::string wanted = std::string(channel) + "_volume";
        const auto* key =
            std::find(std::begin(settings::kVolumeKeys), std::end(settings::kVolumeKeys), std::string_view(wanted));
        if (key == std::end(settings::kVolumeKeys))
            throw std::logic_error("volume_entries: unknown channel \"" + std::string(channel) + "\"");
        entries.push_back(
            {*key, kTabSound, Kind::Number, section, *key, settings::kVolumeDefault, 0, settings::kVolumeMax, 5});
    }
    return entries;
}

// Tab Game.
inline Entry skip_intro_entry(const char* section) {
    return {settings::kSkipIntroKey,    kTabGame, Kind::Toggle, section, settings::kSkipIntroKey,
            settings::kSkipIntroDefault};
}

// Tab Controls. The menu stores the key by name: Hooks::key_name and key_code (re/key_names.h).
inline Entry menu_key_entry(const char* section) {
    return {settings::kMenuKeyKey,        kTabControls, Kind::Key, section, settings::kMenuKeyKey,
            settings::kMenuKeyDefaultCode};
}

// Only add the Controls row if the game's window backend supports it.
inline void add_unfocused_input_entry(std::vector<Entry>& entries, const char* section, bool supported) {
    if (!supported) return;
    Entry entry{settings::kUnfocusedInputKey,    kTabControls, Kind::Toggle, section, settings::kUnfocusedInputKey,
                settings::kUnfocusedInputDefault};
    entry.title = settings::kUnfocusedInputLabel;
    entry.help = "Keys typed in other apps\nalso control the game.";
    entries.push_back(entry);
}

// One English sentence per finding, none if the menu follows the standard: a tab that is not one of the six, tabs that
// first appear in another order than kStandardTabs, and a row whose id or ini key is an old spelling of a shared
// setting (settings::standard_name_for). Developer rows are not looked at. own_keys: ids and keys the game keeps on
// purpose, the settings of the original, the same list as for re::launcher::setting_problems; such a row keeps its
// spelling, its tab is checked like any other. The list of rules is final: a later version never reports more here, a
// new check is a function of its own.
inline std::vector<std::string> standard_problems(const Entry* entries, std::size_t count,
                                                  const std::vector<std::string>& own_keys = {}) {
    std::vector<std::string> out;
    std::vector<std::string_view> seen;  // tabs in the order they first appear
    const char* const* furthest = std::begin(kStandardTabs);
    const auto own = [&](const char* word) {
        return word && std::find(own_keys.begin(), own_keys.end(), word) != own_keys.end();
    };
    for (std::size_t i = 0; i < count; ++i) {
        const Entry& e = entries[i];
        if (e.developer) continue;
        if (std::find(seen.begin(), seen.end(), std::string_view(e.tab)) == seen.end()) {
            seen.emplace_back(e.tab);
            const auto* tab = std::find(std::begin(kStandardTabs), std::end(kStandardTabs), std::string_view(e.tab));
            if (tab == std::end(kStandardTabs))
                out.push_back("The tab \"" + std::string(e.tab) + "\" is not one of the standard tabs.");
            else if (tab < furthest)
                out.push_back("The tab \"" + std::string(e.tab) + "\" belongs before \"" + *furthest + "\".");
            else
                furthest = tab;
        }
        if (own(e.id) || own(e.key)) continue;
        const char* const key = e.key && std::string_view(e.key) != e.id ? e.key : nullptr;
        for (const char* word : {e.id, key}) {
            if (!word) continue;
            if (const char* standard = settings::standard_name_for(word))
                out.push_back("The row \"" + std::string(e.id) + "\" uses \"" + word + "\", the standard name is \"" +
                              standard + "\".");
        }
    }
    return out;
}

}  // namespace re::menu
