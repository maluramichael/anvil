// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "lantern.h"
#include "re/launcher/standard.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

extern const unsigned char lantern_title[], lantern_lettering[], lantern_icon[];
extern const unsigned int lantern_title_size, lantern_lettering_size, lantern_icon_size;

namespace lantern {

using namespace re::launcher;
namespace ui = re::launcher::ui;

namespace {

const char* const kKeys[][3] = {{"forward", "Forward", "W,Up"}, {"back", "Back", "S,Down"},
                                {"left", "Left", "A,Left"},     {"right", "Right", "D,Right"},
                                {"use", "Light the lamp", "E"}, {"map", "Sea chart", "M"}};

// Three swatches instead of a list: an example for CustomControl.
class LampColour : public ui::CustomControl {
public:
    float height(ui::Painter&, float) override { return 30; }

    void draw(ui::Painter& p, const ui::Rect& area, const Control& control, const ui::ControlState& state) override {
        const std::pair<const char*, ui::Color> colours[] = {
            {"amber", ui::rgb(0xFFB02E)}, {"green", ui::rgb(0x3FA66B)}, {"white", ui::rgb(0xF2F2F2)}};
        for (int i = 0; i < 3; ++i) {
            const float x = swatch(area, i), y = area.cy();
            const bool chosen = control.value == colours[i].first;
            if (chosen) p.canvas.circle(x, y, 14, ui::rgb(0x1C1D22));
            p.canvas.circle(x, y, chosen ? 11.0f : 12.0f, ui::rgb(0xFFFFFF));
            p.canvas.circle(x, y, 10, ui::rgb(0x75767C));  // a rim, so that white shows on white
            const bool lit = !state.disabled && (chosen || state.hover);
            p.canvas.circle(x, y, 9,
                            state.disabled ? ui::rgb(0xD3D3D6)
                            : lit          ? colours[i].second
                                           : ui::mix(colours[i].second, ui::rgb(0xFFFFFF), 0.35f));
        }
    }

    std::optional<std::string> key(const Control& control, ui::Key key) override {
        int at = 0;
        for (size_t i = 0; i < control.choices.size(); ++i)
            if (control.choices[i].value == control.value) at = int(i);
        const int n = int(control.choices.size());
        at = key == ui::Key::Left    ? std::max(0, at - 1)
             : key == ui::Key::Right ? std::min(n - 1, at + 1)
                                     : (at + 1) % n;
        return control.choices[at].value;
    }

    std::optional<std::string> click(const Control& control, ui::Point at, const ui::Rect& area) override {
        for (int i = 0; i < 3 && i < int(control.choices.size()); ++i)
            if (std::abs(at.x - swatch(area, i)) <= 16) return control.choices[i].value;
        return std::nullopt;
    }

private:
    static float swatch(const ui::Rect& area, int i) { return area.x + 16 + float(i) * 38; }
};

Picture picture(const unsigned char* data, unsigned int size) {
    Picture p;
    ui::decode_png(data, size, &p);
    return p;
}

}  // namespace

Info info() {
    return {"lantern", "Lantern Harbor", "1.0", "LANTERN", {"lantern-engine"}};
}

ui::Theme theme() {
    ui::Theme t;
    t.dark = ui::rgb(0x10243A);
    t.light = ui::rgb(0xF4EAD5);
    t.main = ui::rgb(0x2F7D6D);
    t.on_main = ui::rgb(0xFFFFFF);
    t.hot = ui::rgb(0xFFCF5C);
    t.table = ui::rgb(0x0D1826);
    t.play = ui::rgb(0xE4572E);
    t.on_play = ui::rgb(0x1C1D22);
    t.title = picture(lantern_title, lantern_title_size);
    t.lettering = picture(lantern_lettering, lantern_lettering_size);
    t.icon = picture(lantern_icon, lantern_icon_size);
    t.title_focus_x = 0.35f;  // the lighthouse stays when the picture is cropped
    t.folder_hint = "Choose the folder with lantern.dat in it.";
    return t;
}

void add_controls(ui::BoxView& view) {
    view.add_custom("lamp", std::make_shared<LampColour>());
}

void Lantern::declare() {
    add_ini({"game", "lantern.ini"});
    model.add("", Kind::Path, "game_dir", "Game folder").stored("game", "game", "folder").as_switch("-data");

    add_standard_page(model, "game");
    model.add("game", Kind::Choice, "difficulty", "Weather")
        .with_choices({{"calm", "Calm"}, {"breezy", "Breezy"}, {"storm", "Stormy"}})
        .with_default("breezy")
        .in_group("Voyage")
        .with_help("Stormy nights hide the buoys.")
        .stored("game", "game", "weather")
        .as_switch("-weather");
    model.add("game", Kind::Check, "skip_intro", "Skip the intro")
        .in_group("Voyage")
        .stored("game", "game", "skip_intro")
        .as_flag({"-nointro"});
    model.add("game", Kind::Text, "keeper", "Your name")
        .in_group("Keeper")
        .with_default("Ada")
        .with_help("Written on your logbook.")
        .stored("game", "game", "keeper")
        .as_switch("-name");
    model.find("keeper")->max_length = 16;
    model.find("keeper")->forbidden = "\\/\"=";
    model.add("game", Kind::Choice, "lamp", "Lamp colour")
        .with_choices({{"amber", "Amber"}, {"green", "Green"}, {"white", "White"}})
        .with_default("amber")
        .in_group("Keeper")
        .stored("game", "game", "lamp")
        .as_switch("-lamp");
    model.add("game", Kind::Check, "close_on_play", "Close the launcher when the game starts")
        .with_default("1")
        .in_group("Keeper")
        .stored("game", "launcher", "close_on_play");

    add_standard_page(model, "picture");
    model.add("picture", Kind::Choice, "resolution", "Resolution")
        .with_choices({{"0x0", "Automatic"},
                       {"1280x720", "1280 x 720"},
                       {"1920x1080", "1920 x 1080"},
                       {"2560x1440", "2560 x 1440"}})
        .with_default("0x0")
        .in_group("Screen")
        .stored_size("game", "picture", "width", "height")
        .as_switch("-res")
        .arg.none = "0x0";
    model.find("resolution")->editable = true;
    model.add("picture", Kind::Check, "fullscreen", "Full screen")
        .with_default("1")
        .in_group("Screen")
        .stored("game", "picture", "fullscreen")
        .as_flag({"-fullscreen"}, {"-window"});
    model.add("picture", Kind::Check, "vsync", "Wait for the screen (VSync)")
        .with_default("1")
        .in_group("Screen")
        .stored("game", "picture", "vsync")
        .disabled_when(
            [this](const Model& m) { return m.checked("fullscreen") ? std::string() : tr("Only in full screen."); });
    model.add("picture", Kind::Number, "fps", "Frames per second")
        .with_default("60")
        .with_range(30, 240, 10)
        .in_group("Detail")
        .with_help("30 to 240.")
        .stored("game", "picture", "fps")
        .as_switch("-fps");
    model.add("picture", Kind::Slider, "brightness", "Brightness")
        .with_default("50")
        .with_range(0, 100, 5)
        .in_group("Detail")
        .stored("game", "picture", "brightness")
        .as_switch("-gamma");

    add_standard_page(model, "sound");
    const char* const volumes[][3] = {{"music", "Music", "70"}, {"effects", "Effects", "80"}, {"waves", "Waves", "60"}};
    for (const auto& v : volumes)
        model.add("sound", Kind::Slider, v[0], v[1])
            .with_default(v[2])
            .with_range(0, 100, 5)
            .in_group("Volumes")
            .stored("game", "sound", v[0]);
    model.add("sound", Kind::Check, "mute_away", "Quiet while another window is in front")
        .with_default("1")
        .in_group("Behaviour")
        .stored("game", "sound", "mute_in_background");

    add_standard_page(model, "controls");
    for (const auto& k : kKeys) {
        Control& c = model.add("controls", Kind::Keys, k[0], k[1]);
        c.with_default(k[2]).in_group("On the water").stored("game", "keys", k[0]);
        c.max_keys = 2;
    }

    add_standard_page(model, "online");
    model.add("online", Kind::Check, "online", "Sail with others").in_group("Lobby").stored("game", "online", "on");
    const auto only_online = [this](const Model& m) {
        return m.checked("online") ? std::string() : tr("Switch on \"Sail with others\" first.");
    };
    model.add("online", Kind::Text, "server", "Server")
        .with_default("harbor.example.org")
        .in_group("Lobby")
        .stored("game", "online", "server")
        .as_switch("-server")
        .disabled_when(only_online)
        .with_check([this](const Model&, const std::string& v) {
            return v.find(' ') == std::string::npos && v.find('.') != std::string::npos
                       ? std::string()
                       : tr("A server name like harbor.example.org, without spaces.");
        });
    model.add("online", Kind::Button, "ping", "Test the connection").in_group("Lobby").disabled_when(only_online);
    model.find("ping")->long_running = true;
    model.add("online", Kind::Message, "ping_report", "").in_group("Lobby").shown_when([](const Model& m) {
        return !m.value("ping_report").empty();
    });
    model.add("online", Kind::Progress, "charts", "Sea charts loaded").with_default("0.65").in_group("Downloads");

    add_match_report("online", "lantern", "1.0", "race", "https://games.devnetik.de/match-report")
        .stored("game", "online", "match_report")
        .as_flag({"-matchreport"});

    add_standard_page(model, "mods");
    use_mods(join_path(dir(), "mods"), "1.0", "1");
    model.add("mods", Kind::List, "mods", "Load order").with_help("The top one wins. Tick to switch on.");

    add_standard_page(model, "workshop");
    model.add("workshop", Kind::List, "start_at", "Start at")
        .with_choices({{"", "The harbor"}, {"reef", "The reef"}, {"fog", "Fog bank"}, {"light", "The old light"}})
        .in_group("For one start")
        .as_switch("-level");
    model.add("workshop", Kind::Check, "show_fps", "Show frames per second")
        .in_group("For one start")
        .as_flag({"-showfps"});
    model.add("workshop", Kind::Path, "record", "Record a replay to").in_group("For one start").as_switch("-record");
    model.find("record")->path_kind = PathKind::SaveFile;
    model.find("record")->filter = "Replay|*.replay";
    model.add("workshop", Kind::Text, "extra", "More switches").in_group("For one start").as_switch("", Form::Raw);
    model.add("workshop", Kind::Button, "check", "Check the installation").in_group("Installation");
    model.add("workshop", Kind::Message, "check_report", "").in_group("Installation").shown_when([](const Model& m) {
        return !m.value("check_report").empty();
    });
}

FolderState Lantern::check_folder(const std::string& folder) {
    const std::string missing = missing_file(folder, {"lantern.dat"});
    if (!folder.empty() && !missing.empty()) return {false, Severity::Error, tr("Files missing: %1", {missing})};
    return Launcher::check_folder(folder);
}

void Lantern::loaded() {
    changed("online");
}

void Lantern::changed(const std::string& id) {
    if (id == "online") model.find("ping_report")->value.clear();
}

void Lantern::pressed(const std::string& id, Progress& progress) {
    if (id == "ping") {
        // On a worker thread: read the model, report, leave the result for finished().
        for (int i = 1; i <= 20 && !progress.cancelled(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(step_ms));
            progress.report(i / 20.0, tr("Calling %1", {model.value("server")}));
        }
        report_ = progress.cancelled() ? tr("Stopped.") : tr("The harbor master answers.");
    } else if (id == "check") {
        const bool there = folder_state().ok;
        model.find("check_report")->value = there ? tr("All files are there.") : folder_state().text;
        view().refresh();
    }
}

void Lantern::finished(const std::string& id) {
    if (id != "ping") return;
    model.find("ping_report")->value = report_;
    view().refresh();
}

}  // namespace lantern
