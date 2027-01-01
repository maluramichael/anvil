// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Control::formerly: a setting that was renamed keeps the value the player chose.
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "re/clock.h"
#include "re/launcher/launcher.h"
#include "re/test.h"

using re::test::check;
using namespace re::launcher;

namespace {

struct NoView : View {
    void refresh() override {}
    void show(const std::string&, const std::string&) override {}
    void message(Severity, const std::string&) override {}
    int ask(const std::string&, const std::vector<std::string>&, int fallback) override { return fallback; }
    std::string pick(PathKind, const std::string&, const std::string&, const std::string&) override { return {}; }
    bool screenshot(const std::string&) override { return true; }
    void close() override {}
};

using Declare = std::function<void(Model&)>;

// A launcher with one settings file whose controls the test declares. Every key read_value is asked for is noted.
class Renamed : public Launcher {
public:
    Renamed(View& view, Declare controls)
        : Launcher({"anvil-formerly-test", "Test", "1.0", "", {}}, view), controls_(std::move(controls)) {}
    std::vector<std::string> asked;

protected:
    void declare() override {
        add_ini({"game", "game.ini"});
        model.add_page("game", "Game");
        controls_(model);
    }
    std::optional<std::string> read_value(const Control& c, const IniFile& ini, const IniRef& ref) override {
        asked.push_back(ref.section + "." + ref.key);
        return Launcher::read_value(c, ini, ref);
    }

private:
    Declare controls_;
};

void same(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + " (\"" + got + "\", wanted \"" + want + "\")");
}

// A settings file and a launcher that has read it. The background run keeps off the settings of the person.
struct Session {
    Session(const std::string& text, Declare controls, const std::vector<std::string>& more = {})
        : dir(join_path(executable_dir(), "formerly test " + std::to_string(re::process_id()))),
          path(join_path(dir, "game.ini")),
          launcher(view, std::move(controls)) {
        make_dirs(dir);
        check(write_file(path, text), "write " + path);
        std::vector<std::string> args = {"-background", "-ini", path};
        args.insert(args.end(), more.begin(), more.end());
        launcher.start(dir, args);
    }
    // The folder is named after the process, ctest starts one per case: nothing may stay behind.
    ~Session() {
        re::remove_file(path);
        re::remove_dir(dir);
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    std::string value(const std::string& id) const { return launcher.model.value(id); }
    std::string saved() {
        check(launcher.save(), "saved");
        std::string text;
        read_file(path, &text);
        return text;
    }

    std::string dir, path;
    NoView view;
    Renamed launcher;
};

Control& volume(Model& m) {
    return m.add("game", Kind::Slider, "volume", "Volume").with_range(0, 100).with_default("50");
}

void window_mode(Model& m) {
    m.add("game", Kind::Choice, "window", "Window")
        .with_choices({{"window", "Window"}, {"fullscreen", "Full screen"}})
        .with_default("window")
        .stored("game", "display", "window")
        .formerly("video", "Fullscreen", {{"1", "fullscreen"}, {"0", "window"}})
        .formerly("video", "Mode");
}

}  // namespace

RE_TEST(formerly_plain_control_as_before) {
    const std::string text = "; mine\r\n[audio]\r\nVolume=70\r\n\r\n[other]\r\nx = 1";
    const auto plain = [](Model& m) { volume(m).stored("game", "audio", "volume"); };
    Session untouched(text, plain);
    same(untouched.value("volume"), "70", "read");
    same(untouched.saved(), text, "nothing changed: byte for byte");
    Session edited(text, plain);
    edited.launcher.set("volume", "30");
    same(edited.saved(), "; mine\r\n[audio]\r\nVolume=30\r\n\r\n[other]\r\nx = 1\r\n", "only the value");
}

RE_TEST(formerly_without_an_old_key) {
    const std::string text = "[display]\nwindow = fullscreen\n; last line without an end";
    Session s(text, window_mode);
    same(s.saved(), text, "byte for byte");
}

RE_TEST(formerly_value_map) {
    Session s("; mine\n[video]\n; how it looks\nfullscreen = 1\ngamma = 2\n[display]\nvsync = 1\n", window_mode);
    same(s.value("window"), "fullscreen", "mapped");
    check(!s.launcher.model.find("window")->changed() && !s.launcher.model.dirty(), "no change for the person");
    const std::string want = "; mine\n[video]\n; how it looks\ngamma = 2\n[display]\nvsync = 1\nwindow = fullscreen\n";
    same(s.saved(), want, "new key, no old line, the rest stays");
    same(s.saved(), want, "a second save changes nothing");
}

RE_TEST(formerly_value_not_in_the_map_and_order) {
    Session both("[video]\nMode=window\nFullscreen=1\n", window_mode);
    same(both.value("window"), "fullscreen", "the first name given wins");
    same(both.saved(), "[video]\n\n[display]\nwindow=fullscreen\n", "both old lines are gone");
    Session second("[video]\nMode=fullscreen\n", window_mode);
    same(second.value("window"), "fullscreen", "the second name");
    Session foreign("[video]\nFullscreen=borderless\n", window_mode);
    same(foreign.value("window"), "borderless", "not in the map: as it is");
}

RE_TEST(formerly_both_names) {
    const std::string text = "[video]\nFullscreen=1\n[display]\nwindow=window\n";
    Session s(text, window_mode);
    same(s.value("window"), "window", "the new name wins");
    same(s.saved(), text, "not written, so nothing is removed");
    s.launcher.set("window", "fullscreen");
    same(s.saved(), "[video]\n[display]\nwindow=fullscreen\n", "written: the old line goes");
}

RE_TEST(formerly_changed_before_the_save) {
    Session s("[video]\nFullscreen=1\n", window_mode);
    s.launcher.set("window", "window");
    same(s.saved(), "[video]\n\n[display]\nwindow=window\n", "the choice of the person, no old line");
}

RE_TEST(formerly_scaled) {
    const auto declare = [](Model& m) {
        volume(m).stored("game", "sound", "volume").formerly_scaled("a", "one", 1).formerly_scaled("a", "ten", 10);
    };
    same(Session("[a]\none=0.7\n", declare).value("volume"), "70", "0.7 of 1");
    same(Session("[a]\none=0.700000\n", declare).value("volume"), "70", "as a game prints it");
    same(Session("[a]\nten=7\n", declare).value("volume"), "70", "7 of 10");
    same(Session("[a]\nten=0\n", declare).value("volume"), "0", "silent stays silent");
    same(Session("[a]\nten=12\n", declare).value("volume"), "100", "not above the range");
    same(Session("[a]\none=loud\nten=3\n", declare).value("volume"), "30", "no number: the next name");
    same(Session("[a]\none=loud\n", declare).value("volume"), "50", "no number at all: the default");
    Session s("[a]\nten=7\n", declare);
    same(s.saved(), "[a]\n\n[sound]\nvolume=70\n", "saved");
    const auto fraction = [](Model& m) {
        m.add("game", Kind::Slider, "gamma", "Gamma")
            .with_range(0, 1, 0.05)
            .stored("game", "a", "gamma")
            .formerly_scaled("a", "g", 100);
    };
    same(Session("[a]\ng=70\n", fraction).value("gamma"), "0.7", "a slider with a finer step keeps the fraction");
}

RE_TEST(formerly_sizes) {
    const auto declare = [](Model& m) {
        m.add("game", Kind::Text, "size", "Resolution")
            .with_default("0x0")
            .stored_size("game", "display", "width", "height")
            .formerly_joined("video", "Size")
            .formerly_pair("video", "ResX", "ResY");
    };
    same(Session("[video]\nSize=1280x720\n", declare).value("size"), "1280x720", "joined with x");
    same(Session("[video]\nResX=1280\n", declare).value("size"), "0x0", "half a pair is nothing");
    Session joined("[video]\nSize=1280, 720\n", declare);
    same(joined.value("size"), "1280x720", "joined with a comma");
    same(joined.saved(), "[video]\n\n[display]\nwidth=1280\nheight=720\n", "joined, saved");
    Session pair("[video]\nResX=1280\nResY=720\n[display]\nwidth=800\n", declare);
    same(pair.value("size"), "1280x720", "two old keys");
    same(pair.saved(), "[video]\n[display]\nwidth=1280\nheight=720\n", "pair, saved");
}

RE_TEST(formerly_same_name_in_another_case) {
    const auto vsync = [](Model& m) {
        m.add("game", Kind::Check, "vsync", "VSync").stored("game", "display", "vsync").formerly("Display", "VSync");
    };
    Session s("[Display]\n  VSync = 1\n; end\n", vsync);
    same(s.value("vsync"), "1", "read");
    same(s.saved(), "[Display]\n  vsync = 1\n; end\n", "one line, new spelling, old value");
    // The unit changed with the spelling: the line in the old spelling holds the old unit, once.
    const auto louder = [](Model& m) {
        volume(m).stored("game", "audio", "volume").formerly_scaled("audio", "Volume", 10);
    };
    Session scaled("[audio]\nVolume=7\n", louder);
    same(scaled.value("volume"), "70", "scaled");
    same(scaled.saved(), "[audio]\nvolume=70\n", "scaled, saved");
    same(Session("[audio]\nvolume=7\n", louder).value("volume"), "7", "the new spelling is the new unit");
}

RE_TEST(formerly_name_another_control_uses) {
    const auto declare = [](Model& m) {
        m.add("game", Kind::Text, "a", "A").stored("game", "s", "music").formerly("s", "volume");
        m.add("game", Kind::Text, "b", "B").stored("game", "s", "VOLUME");
    };
    Session s("[s]\nvolume=3\n", declare);
    same(s.saved(), "[s]\nvolume=3\nmusic=3\n", "the line of the other control stays");
}

RE_TEST(formerly_one_old_name_for_two_controls) {
    const auto declare = [](Model& m) {
        m.add("game", Kind::Text, "a", "A").stored("game", "s", "music").formerly("s", "volume");
        m.add("game", Kind::Text, "b", "B").stored("game", "s", "speech").formerly("s", "volume");
    };
    Session s("[s]\nvolume=3\n", declare);
    same(s.saved(), "[s]\nmusic=3\nspeech=3\n", "both take it over");
}

RE_TEST(formerly_asks_read_value) {
    Session s("[video]\nMode=window\n", window_mode);
    check(s.launcher.asked == std::vector<std::string>{"display.window", "video.Fullscreen", "video.Mode"},
          "new name first, then the old ones in order");
}

RE_TEST(formerly_game_folder_of_this_start) {
    const auto declare = [](Model& m) {
        m.add("", Kind::Path, "game_dir", "Folder").stored("game", "game", "folder").formerly("game", "path");
    };
    const std::string text = "[game]\npath=" + executable_dir() + "\n";
    Session named(text, declare, {"-data", join_path(executable_dir(), "elsewhere")});
    same(named.saved(), text, "a folder named with -data is not stored");
    Session stored(text, declare);
    same(stored.saved(), "[game]\nfolder=" + executable_dir() + "\n", "the stored folder moves");
}
