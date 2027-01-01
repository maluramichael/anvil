// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The standard pages and the shared settings of a launcher and the checks a game runs on its own.
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "lantern.h"
#include "re/clock.h"
#include "re/launcher/standard.h"
#include "re/test.h"

using re::test::check;
using namespace re::launcher;

namespace {

// Gives the model of the sample launcher without a window and without files.
struct SampleModel : lantern::Lantern {
    using Lantern::declare;
    using Lantern::Lantern;
};

struct NoView : View {
    void refresh() override {}
    void show(const std::string&, const std::string&) override {}
    void message(Severity, const std::string&) override {}
    int ask(const std::string&, const std::vector<std::string>&, int fallback) override { return fallback; }
    std::string pick(PathKind, const std::string&, const std::string&, const std::string&) override { return {}; }
    bool screenshot(const std::string&) override { return true; }
    void close() override {}
};

// Exactly one finding, and it names `what`.
void one(const Model& model, const std::string& what, const std::vector<std::string>& own = {}) {
    const std::vector<std::string> found = standard_problems(model, own);
    std::string all;
    for (const std::string& f : found) all += " | " + f;
    check(found.size() == 1 && found[0].find(what) != std::string::npos, what + ":" + all);
}

void same(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + " (\"" + got + "\", wanted \"" + want + "\")");
}

std::string joined(const std::vector<std::string>& texts) {
    std::string all;
    for (const std::string& text : texts) all += (all.empty() ? "" : " | ") + text;
    return all;
}

std::string values(const Control& c) {
    if (c.kind == Kind::Check) return c.off + " " + c.on;
    std::string all;
    for (const Choice& choice : c.choices) all += (all.empty() ? "" : " ") + choice.value;
    return all;
}

// One row of the table in docs/launcher.md.
void row(const Control& c, const std::string& id, const std::string& key, const std::string& value_list,
         const std::string& initial, const std::string& label, const std::string& page) {
    same(c.id, id, "id");
    same(c.ini[0].ini + "/" + c.ini[0].section + "/" + c.ini[0].key, "game/display/" + key, id + ": key");
    same(values(c), value_list, id + ": values");
    same(c.value, initial, id + ": default");
    same(c.initial, initial, id + ": default after a reset");
    same(c.label, label, id + ": label");
    same(c.page, page, id + ": page");
}

void all_pages(Model& m) {
    for (const char* page : {"game", "picture", "sound", "controls"}) add_standard_page(m, page);
}

bool throws(const std::function<void()>& action) {
    try {
        action();
    } catch (const std::logic_error&) {
        return true;
    }
    return false;
}

// Exactly one finding of setting_problems, and it names both parts.
void one_setting(const Model& model, const std::string& what, const std::string& standard) {
    const std::vector<std::string> found = setting_problems(model);
    check(found.size() == 1 && found[0].find("\"" + what + "\"") != std::string::npos &&
              found[0].find(standard) != std::string::npos,
          what + ": " + joined(found));
}

// A launcher with one settings file that holds a single check, read when it is made.
class OneCheck : public Launcher {
public:
    OneCheck(View& view, const std::string& text, std::function<void(Model&)> controls)
        : Launcher({"anvil-switch-test", "Test", "1.0", "", {}}, view),
          controls_(std::move(controls)),
          dir_(join_path(executable_dir(), "switch test " + std::to_string(re::process_id()))),
          path_(join_path(dir_, "game.ini")) {
        make_dirs(dir_);
        check(write_file(path_, text), "write " + path_);
        start(dir_, {"-background", "-ini", path_});
    }
    // The folder is named after the process, ctest starts one per case: nothing may stay behind.
    ~OneCheck() override {
        re::remove_file(path_);
        re::remove_dir(dir_);
    }
    OneCheck(const OneCheck&) = delete;
    OneCheck& operator=(const OneCheck&) = delete;
    std::string saved() {
        check(save(), "saved");
        std::string text;
        read_file(path_, &text);
        return text;
    }

protected:
    void declare() override {
        add_ini({"game", "game.ini"});
        add_standard_page(model, "game");
        controls_(model);
    }

private:
    std::function<void(Model&)> controls_;
    std::string dir_, path_;
};

}  // namespace

RE_TEST(launcher_standard_sample) {
    NoView view;
    SampleModel sample(lantern::info(), view);
    sample.declare();
    check(standard_problems(sample.model, {"workshop"}).empty(), "the sample follows the standard");
    one(sample.model, "workshop");
    same(joined(setting_problems(sample.model)), "", "the sample spells its settings like the others");
}

RE_TEST(launcher_standard_table) {
    int rank = -1;
    for (const KnownPage& page : known_pages()) {
        check(page.rank > rank, std::string("ranks ascend: ") + page.id);
        rank = page.rank;
        check(known_page(page.id) == &page, std::string("found again: ") + page.id);
    }
    check(!known_page("video"), "an unknown id");
    Model m;
    check(add_standard_page(m, "picture").title == "Picture" && !m.pages()[0].developer, "title and no developer");
    check(add_standard_page(m, "workshop").developer, "the workshop is for developers");
    bool thrown = false;
    try {
        add_standard_page(m, "video");
    } catch (const std::logic_error&) {
        thrown = true;
    }
    check(thrown, "an unknown id throws");
}

RE_TEST(launcher_standard_findings) {
    {
        Model m;
        m.add_page("video", "Video");
        one(m, "not a standard page");
        check(standard_problems(m, {"video"}).empty(), "a page the game has for a reason");
    }
    {
        Model m;
        m.add_page("picture", "Graphics");
        one(m, "has the title");
    }
    {
        Model m;
        add_standard_page(m, "sound");
        m.add_page("player2", "Player 2");
        add_standard_page(m, "picture");
        one(m, "is declared after", {"player2"});
    }
    for (const char* id : {"picture", "sound", "controls"}) {
        Model m;
        add_standard_page(m, "settings");
        add_standard_page(m, id);
        one(m, "stands in place of");
    }
    {
        Model m;
        add_standard_page(m, "game");
        add_standard_page(m, "picture");
        m.add("picture", Kind::Check, "cheats", "Cheats");
        one(m, "control \"cheats\"");
        m.remove("cheats");
        m.add("game", Kind::Check, "cheats", "Cheats");
        check(standard_problems(m).empty(), "cheats on the page Game");
    }
    for (const char* id : {"cheats", "workshop"}) {
        Model m;
        add_standard_page(m, id);
        one(m, "for players");
        check(standard_problems(m, {id}).empty(), "named as own page");
    }
}

RE_TEST(launcher_settings_table) {
    using re::settings::Volume;
    Model m;
    all_pages(m);
    const std::string ini = "game", at = "display";
    row(add_window_mode(m, ini, at, false), "window", "window", "windowed borderless", "borderless", "Window mode",
        "picture");
    row(add_window_mode(m, ini, at, true), "window", "window", "windowed borderless fullscreen", "borderless",
        "Window mode", "picture");
    const Control& size = add_window_size(m, ini, at);
    row(size, "window_size", "width", "0x0 1280x720 1920x1080 2560x1440", "0x0", "Window size", "picture");
    check(size.size_pair && size.editable && size.ini[1].key == "height", "two keys and any size");
    row(add_integer_scale(m, ini, at), "integer_scale", "integer_scale", "0 1", "0", "Sharp pixels", "picture");
    const Control& zoom = add_zoom(m, ini, at);
    row(zoom, "zoom", "zoom", "auto 1x 2x 3x 4x", "auto", "Zoom", "picture");
    same(zoom.choices.front().label, "Automatic", "first label");
    row(add_borders(m, ini, at), "borders", "borders", "blur black", "blur", "Borders", "picture");
    row(add_vsync(m, ini, at), "vsync", "vsync", "0 1", "1", "Vertical sync", "picture");
    const std::pair<Volume, std::pair<const char*, const char*>> volumes[] = {
        {Volume::Master, {"master_volume", "Volume"}},
        {Volume::Music, {"music_volume", "Music"}},
        {Volume::Sfx, {"sfx_volume", "Effects"}},
        {Volume::Voice, {"voice_volume", "Voices"}}};
    for (const auto& v : volumes) {
        const Control& c = add_volume(m, ini, at, v.first);
        row(c, v.second.first, v.second.first, "", "100", v.second.second, "sound");
        check(c.kind == Kind::Slider && c.min == 0 && c.max == 100, "0 to 100");
    }
    row(add_skip_intro(m, ini, at), "skip_intro", "skip_intro", "0 1", "1", "Skip the intro", "game");
    row(add_cheats(m, ini, at), "cheats", "cheats", "0 1", "0", "Cheats", "game");
    row(add_menu_key(m, ini, at), "menu_key", "menu_key", "", "F10", "Menu key", "controls");
    row(add_close_on_play(m, ini, at), "close_on_play", "close_on_play", "0 1", "1",
        "Close the launcher when the game starts", "game");
    same(joined(setting_problems(m)), "", "the functions follow their own table");
    same(joined(standard_problems(m)), "", "on the standard pages");
}

RE_TEST(launcher_settings_defaults_of_the_game) {
    Model m;
    add_standard_page(m, "game");
    add_standard_page(m, "settings");
    same(add_window_mode(m, "game", "", true, "fullscreen").value, "fullscreen", "window");
    same(add_window_size(m, "game", "", 1280, 720).value, "1280x720", "size");
    same(add_integer_scale(m, "game", "", true).value, "1", "integer_scale");
    same(add_borders(m, "game", "", "black").value, "black", "borders");
    same(add_vsync(m, "game", "", false).value, "0", "vsync");
    same(add_volume(m, "game", "", re::settings::Volume::Music, 70).value, "70", "music_volume");
    same(add_skip_intro(m, "game", "", false).value, "0", "skip_intro");
    same(add_cheats(m, "game", "", true).value, "1", "cheats");
    same(add_menu_key(m, "game", "", "F1").value, "F1", "menu_key");
    same(add_close_on_play(m, "game", "", false).value, "0", "close_on_play");
    for (const char* id : {"window", "window_size", "borders", "music_volume", "menu_key"})
        same(m.find(id)->page, "settings", std::string("the single page: ") + id);
    same(m.find("skip_intro")->page, "game", "the page Game stays");
    check(throws([&] { add_window_mode(m, "game", "", false, "fullscreen"); }), "a default that is not offered");
}

RE_TEST(launcher_settings_renderer) {
    Model m;
    all_pages(m);
    row(add_renderer(m, "game", "display", {"auto", "d3d9", "opengl"}), "renderer", "renderer", "auto d3d9 opengl",
        "auto", "Renderer", "picture");
    same(m.find("renderer")->choices[1].label, "Direct3D 9", "label");
    row(add_renderer(m, "game", "display", {"auto", "gdi"}, "gdi"), "renderer", "renderer", "auto gdi", "gdi",
        "Renderer", "picture");
    row(add_renderer(m, "game", "display", {"software", "d3d11", "vulkan"}), "renderer", "renderer",
        "software d3d11 vulkan", "software", "Renderer", "picture");
    same(m.find("renderer")->choices[2].label, "vulkan", "a value without a label of its own");
    same(joined(setting_problems(m)), "", "any list in lower case");
    check(throws([&] { add_renderer(m, "game", "display", {"auto", "D3D9"}); }), "upper case");
    check(throws([&] { add_renderer(m, "game", "display", {}); }), "no values");
    check(throws([&] { add_renderer(m, "game", "display", {"auto"}, "gdi"); }), "a default outside the list");
}

RE_TEST(launcher_settings_old_spellings) {
    const std::pair<const char*, const char*> old_keys[] = {{"window_mode", "window"},
                                                            {"mode", "window"},
                                                            {"Mode", "window"},
                                                            {"Fullscreen", "window"},
                                                            {"integer", "integer_scale"},
                                                            {"IntegerScale", "integer_scale"},
                                                            {"Borders", "borders"},
                                                            {"VSync", "vsync"},
                                                            {"Renderer", "renderer"},
                                                            {"SkipIntro", "skip_intro"},
                                                            {"Skip Movies", "skip_intro"},
                                                            {"MenuKey", "menu_key"},
                                                            {"Menu Key", "menu_key"},
                                                            {"Cheats", "cheats"},
                                                            {"volume_music", "music_volume"},
                                                            {"volume_effects", "sfx_volume"},
                                                            {"volume_speech", "voice_volume"},
                                                            {"Music Volume", "music_volume"},
                                                            {"SFX Volume", "sfx_volume"},
                                                            {"sound_volume", "sfx_volume"},
                                                            {"volume_sfx", "sfx_volume"},
                                                            {"resolution", "width, height"}};
    for (const auto& old : old_keys) {
        Model m;
        all_pages(m);
        m.add("picture", Kind::Text, "x", "X").stored("game", "s", old.first);
        one_setting(m, old.first, std::string("\"") + old.second + "\"");
        same(joined(standard_problems(m)), "", "the check of the pages says nothing about it");
        same(joined(setting_problems(m, {old.first})), "", "kept on purpose");
    }
    check(!re::settings::standard_name_for("vsync") && !re::settings::standard_name_for("gamma"), "names of today");
    Model m;
    m.add("sound", Kind::Check, "vsync", "VSync").stored("game", "s", "VSync");
    one_setting(m, "VSync", "\"vsync\"");  // one sentence, not a second one for the id
}

RE_TEST(launcher_settings_differences) {
    const auto alone = [](const std::function<void(Model&)>& declare, const std::string& what,
                          const std::string& standard) {
        Model m;
        all_pages(m);
        declare(m);
        one_setting(m, what, standard);
    };
    alone([](Model& m) { m.add("picture", Kind::Check, "vsync", "V").stored("game", "s", "sync"); }, "sync",
          "\"vsync\"");
    alone([](Model& m) { m.add("picture", Kind::Choice, "window_size", "S").stored("game", "s", "size"); }, "size",
          "\"width, height\"");
    alone([](Model& m) { add_vsync(m, "game", "s").with_words("yes", "no"); }, "vsync", "1, 0");
    alone([](Model& m) { add_window_mode(m, "game", "s", true).choices[0].value = "window"; }, "window",
          "windowed, borderless, fullscreen");
    alone([](Model& m) { add_borders(m, "game", "s").choices.pop_back(); }, "borders", "blur, black");
    alone([](Model& m) { add_volume(m, "game", "s", re::settings::Volume::Sfx).with_range(0, 10); }, "sfx_volume",
          "0 to 100");
    alone([](Model& m) { add_renderer(m, "game", "s", {"auto", "gdi"}).choices[1].value = "GDI"; }, "GDI",
          "lower case");
    alone([](Model& m) { m.add("picture", Kind::Choice, "vsync", "V").stored("game", "s", "vsync"); }, "vsync",
          "another kind");
    Model m;
    add_volume(m, "game", "s", re::settings::Volume::Music).with_range(0, 10).ini[0].key = "volume_music";
    check(setting_problems(m).size() == 2, "the spelling and the range: " + joined(setting_problems(m)));
    same(joined(setting_problems(m, {"volume_music"})), "", "a setting of the original");
    m.add("game", Kind::Check, "cheats", "Cheats").as_flag({"-cheats"});
    same(joined(setting_problems(m, {"volume_music"})), "", "a start switch is stored nowhere");
}

RE_TEST(launcher_settings_words_of_a_check) {
    using re::settings::parse_switch;
    for (const char* on : {"1", "yes", "YES", "On", "true"}) check(parse_switch(on) == true, on);
    for (const char* off : {"0", "No", "OFF", "false"}) check(parse_switch(off) == false, off);
    for (const char* other : {"maybe", "", "2", "yes "}) check(!parse_switch(other), other);

    NoView view;
    const auto skip = [](Model& m) { add_skip_intro(m, "game", "game", false); };
    const auto file = [](const std::string& word) { return "; mine\n[game]\nskip_intro=" + word + "\n"; };
    for (const char* on : {"1", "yes", "YES", "On", "true"}) {
        OneCheck launcher(view, file(on), skip);
        check(launcher.model.checked("skip_intro") && !launcher.model.dirty(), std::string("ticked: ") + on);
        same(launcher.saved(), file(on), "nothing changed, nothing written");
        launcher.set("skip_intro", "0");
        same(launcher.saved(), file("0"), "ticked off");
    }
    for (const char* off : {"0", "No", "OFF", "false", "maybe"}) {
        OneCheck launcher(view, file(off), skip);
        check(!launcher.model.checked("skip_intro") && !launcher.model.dirty(), std::string("not ticked: ") + off);
        same(launcher.saved(), file(off), "nothing changed, nothing written");
        launcher.set("skip_intro", "1");
        same(launcher.saved(), file("1"), "ticked");
    }
    OneCheck words(view, file("true"), [](Model& m) {
        m.add("game", Kind::Check, "skip_intro", "S").with_words("yes", "no").stored("game", "game", "skip_intro");
    });
    check(words.model.checked("skip_intro"), "words of its own");
    words.set("skip_intro", "0");
    same(words.saved(), file("no"), "writes its own words");
    words.set("skip_intro", "1");
    same(words.saved(), file("yes"), "writes its own words");
    OneCheck inverted(view, file("false"), [](Model& m) {
        m.add("game", Kind::Check, "skip_intro", "S").with_words("no", "yes").stored("game", "game", "skip_intro");
    });
    check(inverted.model.checked("skip_intro"), "a check that is ticked for no");
}
