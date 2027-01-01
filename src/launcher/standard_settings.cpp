// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The settings every launcher shares and the check that a game spells them like the others.
#include <algorithm>
#include <stdexcept>

#include "re/launcher/standard.h"
#include "re/window_size.h"

namespace re::launcher {
namespace {

using settings::Volume;

constexpr Volume kVolumes[] = {Volume::Master, Volume::Music, Volume::Sfx, Volume::Voice};
constexpr const char* kVolumeLabels[] = {"Volume", "Music", "Effects", "Voices"};

bool has_page(const Model& model, const std::string& id) {
    return std::any_of(model.pages().begin(), model.pages().end(), [&](const Page& p) { return p.id == id; });
}

// A game with few settings has the single page "settings" in place of "picture", "sound" and "controls".
std::string settings_page(const Model& model, const std::string& id) {
    return !has_page(model, id) && has_page(model, "settings") ? "settings" : id;
}

Control& add_check(Model& model, const std::string& page, const char* key, const char* label, const std::string& ini,
                   const std::string& section, bool initial) {
    Control& c = model.add(page, Kind::Check, key, label).stored(ini, section, key);
    return c.with_default(initial ? c.on : c.off);
}

Control& add_choice(Model& model, const char* key, const char* label, const std::string& ini,
                    const std::string& section, std::vector<Choice> choices, const std::string& initial) {
    if (std::none_of(choices.begin(), choices.end(), [&](const Choice& c) { return c.value == initial; }))
        throw std::logic_error(std::string(key) + ": the default \"" + initial + "\" is not one of the values");
    return model.add(settings_page(model, "picture"), Kind::Choice, key, label)
        .with_choices(std::move(choices))
        .with_default(initial)
        .stored(ini, section, key);
}

std::string renderer_label(const std::string& value) {
    static const char* const kLabels[][2] = {{"auto", "Automatic"}, {"d3d9", "Direct3D 9"}, {"d3d11", "Direct3D 11"},
                                             {"opengl", "OpenGL"},  {"gdi", "GDI"},         {"software", "Software"}};
    for (const auto& pair : kLabels)
        if (value == pair[0]) return pair[1];
    return value;
}

bool has_choice(const Control& c, const std::string& value) {
    return std::any_of(c.choices.begin(), c.choices.end(), [&](const Choice& choice) { return choice.value == value; });
}

// The control the functions below make for this id, nullptr if it is not the id of a shared setting.
const Control* standard_control(const Control& c, Model& model) {
    for (const Volume channel : kVolumes) add_volume(model, "", "", channel);
    add_window_mode(model, "", "", has_choice(c, settings::kWindowValues[2]));
    add_window_size(model, "", "");
    add_integer_scale(model, "", "");
    add_zoom(model, "", "");
    add_borders(model, "", "");
    add_renderer(model, "", "", {"auto"});
    add_vsync(model, "", "");
    add_skip_intro(model, "", "");
    add_cheats(model, "", "");
    add_menu_key(model, "", "");
    add_unfocused_input(model, "", "", true);
    add_close_on_play(model, "", "");
    return model.find(c.id);
}

std::string key_text(const std::vector<IniRef>& refs, size_t count) {
    std::string text;
    for (size_t i = 0; i < std::min(count, refs.size()); ++i) text += (i ? ", " : "") + refs[i].key;
    return text;
}

std::string values_text(const Control& c) {
    if (c.kind == Kind::Check) return c.on + ", " + c.off;
    std::string text;
    for (const Choice& choice : c.choices) text += (text.empty() ? "" : ", ") + choice.value;
    return text;
}

void check_values(const Control& c, const Control& standard, std::vector<std::string>* out) {
    const std::string start = "The control \"" + c.id + "\" ";
    if (c.kind != standard.kind) {
        out->push_back(start + "is another kind of control than the standard one.");
    } else if (standard.id == settings::kRendererKey) {
        for (const Choice& choice : c.choices)
            if (choice.value != lower(choice.value))
                out->push_back(start + "has the value \"" + choice.value + "\", the standard is lower case.");
    } else if (c.kind == Kind::Slider) {
        if (c.min != standard.min || c.max != standard.max)
            out->push_back(start + "has another range, the standard one is 0 to " +
                           std::to_string(settings::kVolumeMax) + ".");
    } else if (standard.id != kWindowSizeId &&
               values_text(c) != values_text(standard)) {  // the sizes are the game's choice
        out->push_back(start + "has the values " + values_text(c) + ", the standard ones are " + values_text(standard) +
                       ".");
    }
}

// true if a key is one of the old spellings.
bool check_old_keys(const Control& c, std::vector<std::string>* out) {
    bool found = false;
    for (const IniRef& ref : c.ini) {
        const char* standard = settings::standard_name_for(ref.key);
        if (!standard) continue;
        found = true;
        out->push_back("The control \"" + c.id + "\" is stored as \"" + ref.key + "\", the standard name is \"" +
                       standard + "\".");
    }
    return found;
}

}  // namespace

Control& add_window_mode(Model& model, const std::string& ini, const std::string& section, bool exclusive,
                         const std::string& initial) {
    std::vector<Choice> choices = {{settings::kWindowValues[0], "Window"}, {settings::kWindowValues[1], "Borderless"}};
    if (exclusive) choices.push_back({settings::kWindowValues[2], "Full screen"});
    return add_choice(model, settings::kWindowKey, "Window mode", ini, section, std::move(choices), initial)
        .with_help("Alt+Enter switches it in the game.");
}

Control& add_window_size(Model& model, const std::string& ini, const std::string& section, int width, int height) {
    std::vector<Choice> choices;
    for (const WindowSize size : kWindowSizes)
        choices.push_back({window_size_text(size), size.automatic() ? "Automatic" : window_size_text(size, " x ")});
    Control& c = model.add(settings_page(model, "picture"), Kind::Choice, kWindowSizeId, kWindowSizeLabel)
                     .with_choices(std::move(choices))
                     .with_default(window_size_text({width, height}))
                     .stored_size(ini, section, settings::kWidthKey, settings::kHeightKey);
    c.editable = true;
    return c;
}

Control& add_integer_scale(Model& model, const std::string& ini, const std::string& section, bool initial) {
    return add_check(model, settings_page(model, "picture"), settings::kIntegerScaleKey, "Sharp pixels", ini, section,
                     initial)
        .with_help("Enlarges the picture only by whole numbers.");
}

Control& add_zoom(Model& model, const std::string& ini, const std::string& section) {
    std::vector<Choice> choices = {{settings::kZoomValues[0], "Automatic"}};
    for (int factor = 1; factor <= settings::kZoomMax; ++factor) {
        const char* value = settings::kZoomValues[factor];
        choices.push_back({value, value});
    }
    return add_choice(model, settings::kZoomKey, "Zoom", ini, section, std::move(choices),
                      settings::kZoomValues[settings::kZoomDefault])
        .with_help("Uses the selected zoom or the largest whole zoom that fits.");
}

Control& add_borders(Model& model, const std::string& ini, const std::string& section, const std::string& initial) {
    return add_choice(model, settings::kBordersKey, "Borders", ini, section,
                      {{settings::kBordersValues[0], "Blurred"}, {settings::kBordersValues[1], "Black"}}, initial)
        .with_help("What fills the screen beside the picture.");
}

Control& add_renderer(Model& model, const std::string& ini, const std::string& section,
                      const std::vector<std::string>& values, const std::string& initial) {
    if (values.empty()) throw std::logic_error("add_renderer: no values");
    std::vector<Choice> choices;
    for (const std::string& value : values) {
        if (value != lower(value)) throw std::logic_error("add_renderer: \"" + value + "\" is not in lower case");
        choices.push_back({value, renderer_label(value)});
    }
    return add_choice(model, settings::kRendererKey, "Renderer", ini, section, std::move(choices),
                      initial.empty() ? values[0] : initial)
        .with_help("What draws the picture. Change it if the game stays black.");
}

Control& add_vsync(Model& model, const std::string& ini, const std::string& section, bool initial) {
    return add_check(model, settings_page(model, "picture"), settings::kVsyncKey, "Vertical sync", ini, section,
                     initial)
        .with_help("Waits for the screen, so the picture does not tear.");
}

Control& add_volume(Model& model, const std::string& ini, const std::string& section, Volume channel, int initial) {
    const auto i = static_cast<size_t>(channel);
    const char* const key = settings::kVolumeKeys[i];
    return model.add(settings_page(model, "sound"), Kind::Slider, key, kVolumeLabels[i])
        .with_range(0, settings::kVolumeMax, 5)
        .with_default(std::to_string(initial))
        .stored(ini, section, key);
}

Control& add_skip_intro(Model& model, const std::string& ini, const std::string& section, bool initial) {
    return add_check(model, "game", settings::kSkipIntroKey, "Skip the intro", ini, section, initial);
}

Control& add_cheats(Model& model, const std::string& ini, const std::string& section, bool initial) {
    return add_check(model, "game", settings::kCheatsKey, "Cheats", ini, section, initial)
        .with_help("Adds a page with cheats to the menu in the game.");
}

Control& add_menu_key(Model& model, const std::string& ini, const std::string& section, const std::string& initial) {
    Control& c = model.add(settings_page(model, "controls"), Kind::Keys, settings::kMenuKeyKey, "Menu key")
                     .with_default(initial)
                     .with_help("Opens the menu in the game.")
                     .stored(ini, section, settings::kMenuKeyKey);
    c.max_keys = 1;
    return c;
}

void add_unfocused_input(Model& model, const std::string& ini, const std::string& section, bool supported) {
    if (!supported) return;
    add_check(model, settings_page(model, "controls"), settings::kUnfocusedInputKey, settings::kUnfocusedInputLabel,
              ini, section, settings::kUnfocusedInputDefault)
        .with_help("Keys typed in other apps also control the game.");
}

Control& add_close_on_play(Model& model, const std::string& ini, const std::string& section, bool initial) {
    return add_check(model, "game", settings::kCloseOnPlayKey, "Close the launcher when the game starts", ini, section,
                     initial);
}

std::vector<std::string> setting_problems(const Model& model, const std::vector<std::string>& own_keys) {
    std::vector<std::string> out;
    for (const Control& c : model.controls()) {
        const auto own = [&](const IniRef& ref) {
            return std::find(own_keys.begin(), own_keys.end(), ref.key) != own_keys.end();
        };
        if (std::any_of(c.ini.begin(), c.ini.end(), own)) continue;
        const bool old = check_old_keys(c, &out);
        Model table;
        const Control* standard = standard_control(c, table);
        if (!standard) continue;
        // Further keys behind the standard ones are fine: the same value for another reader.
        const std::string key = key_text(c.ini, standard->ini.size()), wanted = key_text(standard->ini, 2);
        if (!old && !c.ini.empty() && key != wanted)
            out.push_back("The control \"" + c.id + "\" is stored as \"" + key + "\", the standard name is \"" +
                          wanted + "\".");
        check_values(c, *standard, &out);
    }
    return out;
}

}  // namespace re::launcher
