// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The settings every game has: one spelling for the keys and values of the ini file, and their defaults. Engine,
// launcher (re/launcher/standard.h) and menu of a game take them from here. The section is the choice of the game.
#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "re/strings.h"
#include "re/vk.h"

namespace re::settings {

inline constexpr const char* kWindowKey = "window";
inline constexpr const char* kWindowValues[] = {"windowed", "borderless", "fullscreen"};
inline constexpr const char* kWindowDefault = "borderless";

inline constexpr const char* kWindowSizeId = "window_size";
inline constexpr const char* kWidthKey = "width";  // 0 and 0: automatic
inline constexpr const char* kHeightKey = "height";
inline constexpr int kWidthDefault = 0;
inline constexpr int kHeightDefault = 0;

inline constexpr const char* kIntegerScaleKey = "integer_scale";
inline constexpr bool kIntegerScaleDefault = false;

// The choice index is the requested whole factor. Zero keeps the game's automatic scaling.
inline constexpr const char* kZoomKey = "zoom";
inline constexpr const char* kZoomValues[] = {"auto", "1x", "2x", "3x", "4x"};
inline constexpr int kZoomDefault = 0;
inline constexpr int kZoomMax = 4;

constexpr int zoom_factor(std::string_view value) {
    for (int factor = kZoomDefault; factor <= kZoomMax; ++factor)
        if (value == kZoomValues[factor]) return factor;
    return kZoomDefault;
}

inline constexpr const char* kBordersKey = "borders";
inline constexpr const char* kBordersValues[] = {"blur", "black"};
inline constexpr const char* kBordersDefault = "blur";

inline constexpr const char* kRendererKey = "renderer";  // the values are the choice of the game, in lower case

inline constexpr const char* kVsyncKey = "vsync";
inline constexpr bool kVsyncDefault = true;

enum class Volume { Master, Music, Sfx, Voice };
inline constexpr const char* kVolumeKeys[] = {"master_volume", "music_volume", "sfx_volume", "voice_volume"};
inline constexpr int kVolumeMax = 100;  // from 0
inline constexpr int kVolumeDefault = 100;

inline constexpr const char* kSkipIntroKey = "skip_intro";
inline constexpr bool kSkipIntroDefault = true;

inline constexpr const char* kCheatsKey = "cheats";
inline constexpr bool kCheatsDefault = false;

inline constexpr const char* kUnfocusedInputKey = "unfocused_input";
inline constexpr bool kUnfocusedInputDefault = false;
inline constexpr const char* kUnfocusedInputLabel = "Play without window focus";

inline constexpr const char* kMenuKeyKey = "menu_key";  // a name of re/key_names.h
inline constexpr const char* kMenuKeyDefault = "F10";
inline constexpr int kMenuKeyDefaultCode = kVkF10;

inline constexpr const char* kCloseOnPlayKey = "close_on_play";  // read by the launcher only
inline constexpr bool kCloseOnPlayDefault = true;

// The words of a switch in any case: "1", "yes", "on", "true" and "0", "no", "off", "false". Nothing for other words.
inline std::optional<bool> parse_switch(std::string_view word) {
    const std::string text(word);
    for (const char* on : {"1", "yes", "on", "true"})
        if (iequals(text, on)) return true;
    for (const char* off : {"0", "no", "off", "false"})
        if (iequals(text, off)) return false;
    return std::nullopt;
}

struct OldKey {
    const char* old_key;
    const char* key;
};

// Spellings the games had before, exactly as they were written.
inline constexpr OldKey kOldKeys[] = {
    {"window_mode", kWindowKey},
    {"mode", kWindowKey},
    {"Mode", kWindowKey},
    {"Fullscreen", kWindowKey},
    {"integer", kIntegerScaleKey},
    {"IntegerScale", kIntegerScaleKey},
    {"Borders", kBordersKey},
    {"VSync", kVsyncKey},
    {"Renderer", kRendererKey},
    {"SkipIntro", kSkipIntroKey},
    {"Skip Movies", kSkipIntroKey},
    {"MenuKey", kMenuKeyKey},
    {"Menu Key", kMenuKeyKey},
    {"Cheats", kCheatsKey},
    {"volume_music", kVolumeKeys[1]},
    {"Music Volume", kVolumeKeys[1]},
    {"volume_effects", kVolumeKeys[2]},
    {"volume_sfx", kVolumeKeys[2]},
    {"sound_volume", kVolumeKeys[2]},
    {"SFX Volume", kVolumeKeys[2]},
    {"volume_speech", kVolumeKeys[3]},
    {"resolution", "width, height"},  // one old key, two of today
};

// The name of today for one of the old spellings, nullptr for any other key.
constexpr const char* standard_name_for(std::string_view old_key) {
    for (const OldKey& entry : kOldKeys)
        if (old_key == entry.old_key) return entry.key;
    return nullptr;
}

}  // namespace re::settings
