// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The launcher view, drawn without a window: every control in every state and every screen of the sample launcher
// against the pictures in tests/pictures/, and what keyboard, controller and mouse do.
//   ANVIL_UPDATE_PICTURES=1 anvil_test . launcher_ui     writes the pictures anew; look at them before the commit.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "lantern.h"
#include "re/clock.h"
#include "re/launcher/standard.h"
#include "re/launcher/system.h"
#include "re/match_report.h"
#include "re/test.h"

namespace {

using re::test::check;
using namespace re::launcher;
using namespace re::launcher::ui;

#ifdef _WIN32
const char* const kEngineName = "lantern-engine";
const char* const kEngineFile = "lantern-engine.exe";
#else
const char* const kEngineName = "lantern-engine.exe";  // the command line reads the same on every system
const char* const kEngineFile = "lantern-engine.exe";
#endif

// The sample without what depends on the machine: the game folder is always there, the long action stands still.
struct Game : lantern::Lantern {
    using Lantern::Lantern;
    std::string missing;
    FolderState found{true, Severity::Ok, "Ready to play."};
    std::vector<std::string> started;
    std::atomic<bool> reported{false};

protected:
    FolderState check_folder(const std::string&) override {
        if (!missing.empty()) return {false, Severity::Error, missing};
        return found;
    }
    void pressed(const std::string& id, Progress& progress) override {
        if (id != "ping") return Lantern::pressed(id, progress);
        progress.report(0.4, "Calling harbor.example.org");
        reported = true;
        while (!progress.cancelled()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    RunResult run_engine(const Run& r) override {
        started = r.args;
        RunResult result;
        result.started = true;
        return result;
    }
};

struct Rig {
    std::string dir;
    BoxView view;
    std::unique_ptr<Game> game;

    Rig(int width = 1180, int height = 740, float scale = 1, std::vector<std::string> args = {})
        : view(lantern::theme()) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        // ctest runs these cases in several processes at once: the process id keeps their folders apart.
        dir = join_path(join_path(executable_dir(), "launcher ui test"),
                        std::to_string(re::process_id()) + "-" + std::to_string(stamp));
        const auto put = [&](const std::string& name, const std::string& text) {
            make_dirs(parent_dir(join_path(dir, name)));
            check(write_file(join_path(dir, name), text), "write " + name);
        };
        put(kEngineFile, "");
        put("mods/brighter-lamps/mod.ini",
            "[mod]\nname = Brighter Lamps\nversion = 1.2\ndescription = The lamps reach across the whole bay.\n");
        put("mods/brighter-lamps/lamps.txt", "range = 40\n");
        put("mods/old-charts/mod.ini", "[mod]\nname = Old Sea Charts\nversion = 2.0\nmin_engine = 2.0\n");
        put("mods/stormy-season/mod.ini",
            "[mod]\nname = Stormy Season\nversion = 0.9\ndescription = Rain, high waves and darker lamps.\n");
        put("mods/stormy-season/lamps.txt", "range = 20\n");

        Info info = lantern::info();
        info.engines = {kEngineName};
        lantern::add_controls(view);
        game = std::make_unique<Game>(info, view);
        view.attach(*game);
        std::vector<std::string> all = {"-background", "-data", "Games/Lantern Harbor"};
        all.insert(all.end(), args.begin(), args.end());
        game->start(dir, all);
        game->texts.language = "en";  // the pictures must not depend on the machine
        game->model.find("match_report_example")->value =
            re::match::example_text("lantern", "1.0", "race", re::match::System::Windows);
        view.resize(int(float(width) * scale), int(float(height) * scale), scale);
        view.set_motion(false);
        view.render();
    }

    void open(const std::string& page) {
        view.show(page, "");
        view.render();
    }
    void key(Key k, bool shift = false, const std::string& name = "") {
        KeyInput input;
        input.key = k;
        input.shift = shift;
        input.name = name;
        view.key(input);
        view.render();
    }
    void type(const std::string& s) {
        view.text(s);
        view.render();
    }
    void set(const std::string& id, const std::string& value) {
        game->set(id, value);
        view.refresh();
        view.render();
    }
    std::string value(const std::string& id) const { return game->model.value(id); }

    Rect box(const std::string& item) {
        view.render();
        const std::optional<Rect> r = view.item_box(item);
        check(r.has_value(), "no item " + item);
        return r.value_or(Rect{});
    }
    void point(Pointer type, const std::string& item, float dx = 0, float dy = 0) {
        const Rect r = box(item);
        view.pointer(type, r.cx() + dx, r.cy() + dy);
        view.render();
    }
    void click(const std::string& item, float dx = 0, float dy = 0) {
        point(Pointer::Down, item, dx, dy);
        point(Pointer::Up, item, dx, dy);
    }
    void away() {  // the mouse was used last and is over nothing: no hover, no ring
        view.pointer(Pointer::Move, 1, 1);
        view.render();
    }
};

// ---- pictures ----

Picture crop(const Canvas& c, const Rect& r) {
    const int x0 = std::max(0, int(std::floor(r.x))), y0 = std::max(0, int(std::floor(r.y)));
    const int x1 = std::min(c.width(), int(std::ceil(r.right()))),
              y1 = std::min(c.height(), int(std::ceil(r.bottom())));
    Picture p;
    p.width = std::max(0, x1 - x0);
    p.height = std::max(0, y1 - y0);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) p.argb.push_back(c.pixel(x, y));
    return p;
}

// Pictures below each other, a red line between: one file shows all states of one control.
Picture stack(const std::vector<Picture>& parts) {
    Picture out;
    for (const Picture& p : parts) out.width = std::max(out.width, p.width);
    for (const Picture& p : parts) {
        for (int y = 0; y < p.height; ++y)
            for (int x = 0; x < out.width; ++x)
                out.argb.push_back(x < p.width ? p.argb[static_cast<size_t>(y) * p.width + x] : 0xFFFF00FFu);
        out.argb.insert(out.argb.end(), static_cast<size_t>(out.width) * 2, 0xFFFF00FFu);
        out.height += p.height + 2;
    }
    return out;
}

void expect(const std::string& name, const Picture& got) {
    const std::string file = join_path(ANVIL_TEST_PICTURES, name + ".png");
    const std::string update = env_value("ANVIL_UPDATE_PICTURES");
    if (!update.empty() && update != "0") {
        make_dirs(ANVIL_TEST_PICTURES);
        check(write_file(file, encode_png(got)), "write " + file);
        return;
    }
    const std::string actual = join_path(join_path(executable_dir(), "pictures-failed"), name + ".png");
    const auto keep = [&] {
        make_dirs(parent_dir(actual));
        write_file(actual, encode_png(got));
    };
    Picture want;
    if (!load_png(file, &want) || want.width != got.width || want.height != got.height) {
        keep();
        check(false, "picture " + name + " is missing or has another size, see " + actual);
        return;
    }
    // Compilers round the edges a little differently: a pixel counts when a channel is clearly off.
    size_t off = 0;
    for (size_t i = 0; i < got.argb.size(); ++i)
        for (int shift = 0; shift < 24; shift += 8)
            if (std::abs(int((got.argb[i] >> shift) & 255) - int((want.argb[i] >> shift) & 255)) > 24) {
                ++off;
                break;
            }
    if (off <= std::max<size_t>(8, got.argb.size() / 2000)) return;
    keep();
    check(false, "picture " + name + " differs in " + std::to_string(off) + " pixels, see " + actual);
}

void screen(Rig& rig, const std::string& name) {
    expect(name, rig.view.render().picture());
}

// The item at rest, under the mouse, held down and with the focus of the keyboard. grow: left, top, right, bottom.
std::vector<Picture> states(Rig& rig, const std::string& item, float l = 8, float t = 8, float r = 8, float b = 8) {
    const auto cut = [&] {
        const Rect box = rig.box(item);
        return crop(rig.view.render(), {box.x - l, box.y - t, box.w + l + r, box.h + t + b});
    };
    std::vector<Picture> out;
    rig.away();
    out.push_back(cut());
    rig.point(Pointer::Move, item);
    out.push_back(cut());
    rig.point(Pointer::Down, item);
    out.push_back(cut());
    rig.view.pointer(Pointer::Move, 1, 1);
    rig.view.pointer(Pointer::Up, 1, 1);  // let go beside it: nothing happens
    check(rig.view.focus(item), "focus " + item);
    out.push_back(cut());
    rig.away();
    return out;
}

Picture around(Rig& rig, const std::string& item, float l = 8, float t = 8, float r = 8, float b = 8) {
    const Rect box = rig.box(item);
    return crop(rig.view.render(), {box.x - l, box.y - t, box.w + l + r, box.h + t + b});
}

// ---- every control and state ----

// "Ready to play." says nothing the view does not; a version found or a warning about the folder is shown.
RE_TEST(launcher_ui_shows_what_the_game_says_about_its_folder) {
    const auto picture = [](Severity severity, const std::string& text) {
        Rig rig;
        rig.game->found = {true, severity, text};
        rig.game->recheck();
        rig.view.refresh();
        const Canvas& canvas = rig.view.render();
        return canvas.picture().argb;
    };
    const std::vector<uint32_t> ready = picture(Severity::Ok, "Ready to play.");
    check(picture(Severity::Ok, "Found Lantern Harbor 1.01.") != ready, "the version found");
    check(picture(Severity::Warning, "An unknown version.") != ready, "the warning");
}

RE_TEST(launcher_ui_check) {
    Rig rig;
    rig.open("picture");
    std::vector<Picture> s = states(rig, "c:fullscreen");
    rig.set("fullscreen", "0");
    s.push_back(around(rig, "c:fullscreen"));
    s.push_back(around(rig, "c:vsync", 8, 8, 8, 30));  // disabled, says why
    expect("check", stack(s));
}

RE_TEST(launcher_ui_zoom) {
    Rig rig;
    rig.open("picture");
    add_zoom(rig.game->model, "game", "picture");
    rig.view.refresh();
    check(rig.value("zoom") == "auto", "zoom defaults to Automatic");
    rig.view.focus("c:zoom");
    rig.key(Key::Enter);
    check(rig.view.focused() == "opt:0", "Automatic is the selected choice");
    rig.key(Key::Down);
    rig.key(Key::Enter);
    check(rig.value("zoom") == "1x", "the launcher accepts fixed 1x");
}

RE_TEST(launcher_ui_choice) {
    Rig rig;
    rig.open("picture");
    std::vector<Picture> s = states(rig, "c:window_size", 120);
    rig.view.focus("c:window_size");
    rig.key(Key::Enter);
    check(rig.view.focused() == "opt:0", "the chosen row has the focus, not " + rig.view.focused());
    rig.key(Key::Down);
    s.push_back(around(rig, "c:window_size", 120, 8, 8, 240));  // the open list
    rig.view.focus("own");
    rig.key(Key::Enter);
    rig.type("1600 x");
    s.push_back(around(rig, "own", 30, 140, 30, 12));
    rig.type(" 1000");
    rig.key(Key::Enter);
    check(rig.value("window_size") == "1600x1000", "typed resolution, is " + rig.value("window_size"));
    check(rig.view.focused() == "c:window_size", "back on the choice");
    s.push_back(around(rig, "c:window_size", 120));
    expect("choice", stack(s));
}

RE_TEST(launcher_ui_slider) {
    Rig rig;
    rig.open("picture");
    std::vector<Picture> s = states(rig, "c:brightness", 8, 8, 70);
    rig.set("brightness", "50");  // letting go beside it moved the knob there
    rig.view.focus("c:brightness");
    rig.key(Key::Right);
    check(rig.value("brightness") == "55", "one step right, is " + rig.value("brightness"));
    const Rect box = rig.box("c:brightness");
    rig.view.pointer(Pointer::Down, box.x + 1, box.cy());
    check(rig.value("brightness") == "0", "click at the start, is " + rig.value("brightness"));
    rig.view.pointer(Pointer::Move, box.right() + 50, box.cy() + 60);
    check(rig.value("brightness") == "100", "drag past the end, is " + rig.value("brightness"));
    rig.view.pointer(Pointer::Up, box.right() + 50, box.cy() + 60);
    rig.away();
    s.push_back(around(rig, "c:brightness", 8, 8, 70));
    expect("slider", stack(s));
}

RE_TEST(launcher_ui_binds_mouse_buttons_and_delete) {
    Rig rig;
    rig.open("controls");
    const auto press = [&](const char* name) {
        KeyInput k;
        k.name = name;
        k.mouse = true;
        rig.view.key(k);
    };
    const auto wait = [&] {
        rig.set("use", "E");
        rig.view.focus("c:use#0");
        rig.key(Key::Enter);
    };
    wait();
    press("MouseRight");
    rig.key(Key::Escape);
    check(rig.value("use") == "E", "a binding without mouse keeps waiting for a key, is " + rig.value("use"));
    rig.game->model.find("use")->mouse = true;
    wait();
    press("MouseRight");
    check(rig.value("use") == "MouseRight", "right button, is " + rig.value("use"));
    wait();
    const Rect box = rig.box("c:use#0");
    rig.view.pointer(Pointer::Down, box.cx(), box.cy());
    rig.view.pointer(Pointer::Up, box.cx(), box.cy());
    check(rig.value("use") == "MouseLeft", "a click on the waiting cap, is " + rig.value("use"));
    press("MouseMiddle");
    check(rig.value("use") == "MouseLeft", "nothing waits after it, is " + rig.value("use"));
    wait();
    KeyInput del;
    del.key = Key::Delete;
    del.name = "Delete";
    rig.view.key(del);
    check(rig.value("use") == "Delete", "Delete is a key, is " + rig.value("use"));
    rig.view.focus("c:use#0");
    rig.key(Key::Enter);
    rig.key(Key::Back, false, "Backspace");
    check(rig.value("use") == "Backspace", "Backspace can be bound");
}

RE_TEST(launcher_ui_binds_a_key_with_shift_or_ctrl) {
    Rig rig;
    rig.open("controls");
    const auto wait = [&] {
        rig.set("use", "E");
        rig.view.focus("c:use#0");
        rig.key(Key::Enter);
    };
    wait();
    rig.key(Key::Other, true, "Shift");
    check(rig.value("use") == "Shift", "without chords Shift is a key, is " + rig.value("use"));
    rig.game->model.find("use")->chords = true;
    wait();
    rig.key(Key::Other, true, "Shift");
    check(rig.value("use") == "E", "Shift waits for its key, is " + rig.value("use"));
    rig.key(Key::Other, true, "W");
    check(rig.value("use") == "W", "the key that follows, is " + rig.value("use"));
}

RE_TEST(launcher_ui_text_and_number) {
    Rig rig;
    rig.open("game");
    std::vector<Picture> s = states(rig, "c:keeper");
    rig.view.focus("c:keeper");
    rig.key(Key::Enter);
    rig.key(Key::Back);
    rig.type("da B");
    check(rig.value("keeper") == "Adda B", "typed text, is " + rig.value("keeper"));
    rig.key(Key::Home);
    rig.key(Key::Delete);
    check(rig.value("keeper") == "dda B", "delete at the start, is " + rig.value("keeper"));
    s.push_back(around(rig, "c:keeper"));  // editing, with the caret
    rig.key(Key::Enter);
    rig.set("keeper", "a/b");
    s.push_back(around(rig, "c:keeper", 130, 8, 8, 40));  // the reason in red
    check(!rig.game->problems(false).empty(), "a forbidden character is a problem");
    rig.set("keeper", "");
    s.push_back(around(rig, "c:keeper"));
    expect("text", stack(s));

    rig.open("picture");
    s = states(rig, "c:fps");
    rig.view.focus("c:fps");
    rig.key(Key::Right);
    check(rig.value("fps") == "70", "right adds a step, is " + rig.value("fps"));
    rig.set("fps", "5000");
    s.push_back(around(rig, "c:fps", 190, 8, 8, 40));
    expect("number", stack(s));
}

RE_TEST(launcher_ui_path_and_browse) {
    Rig rig;
    std::string asked;
    Host host;
    host.pick = [&](PathKind kind, const std::string&, const std::string& filter, const std::string&) {
        asked = filter;
        return kind == PathKind::SaveFile ? std::string("C:/Users/keeper/replays/a long night at the reef.replay")
                                          : std::string();
    };
    rig.view.set_host(host);
    rig.open("workshop");
    std::vector<Picture> s = states(rig, "c:record");
    for (const Picture& p : states(rig, "browse:record")) s.push_back(p);
    rig.click("browse:record");
    check(asked == "Replay|*.replay", "the dialog gets the filter");
    check(rig.value("record").find("reef.replay") != std::string::npos, "the chosen file is set");
    rig.away();
    s.push_back(around(rig, "c:record"));  // the end of a long path stays visible
    expect("path", stack(s));
}

RE_TEST(launcher_ui_keys) {
    Rig rig;
    rig.open("controls");
    std::vector<Picture> s = states(rig, "c:forward#0");
    s.push_back(around(rig, "c:use#1"));  // nothing bound
    rig.view.focus("c:use#1");
    rig.key(Key::Enter);
    s.push_back(around(rig, "c:use#1", 360, 8, 8, 32));  // waits for a key, including the hint below
    rig.key(Key::Other, false, "F");
    check(rig.value("use") == "E,F", "a second key, is " + rig.value("use"));
    rig.key(Key::Enter);
    rig.key(Key::Escape);
    check(rig.value("use") == "E,F", "Esc keeps the key");
    rig.key(Key::Enter);
    rig.key(Key::Other, false, "e");
    check(rig.value("use") == "F", "a bound key clears even when another slot is listening");
    rig.set("use", "E,F");
    rig.click("c:use#1");
    rig.click("clear:c:use#0");
    check(rig.value("use") == "F", "mouse clears the first slot while the second slot is listening");
    rig.click("clear:c:use#0");
    check(rig.value("use") == "none", "mouse clears the last key");
    rig.set("use", "E,F");
    rig.click("clear:c:use#1");
    check(rig.value("use") == "E", "mouse clears the second slot");
    rig.set("map", "E");
    check(!rig.game->model.key_conflicts().empty(), "E twice is a conflict");
    s.push_back(around(rig, "c:map#0", 320, 50, 90, 40));  // both rows say so
    expect("keys", stack(s));
}

RE_TEST(launcher_ui_capture_moves_key_and_refuses_menu_key) {
    Rig rig;
    rig.game->model.add("controls", Kind::Keys, "menu_key", "Menu key").with_default("F10").max_keys = 1;
    rig.open("controls");
    rig.view.focus("c:map#0");
    rig.key(Key::Enter);
    rig.key(Key::Other, false, "e");
    check(rig.value("use") == "none" && iequals(rig.value("map"), "E"),
          "the latest capture owns E and the previous action is unbound");
    rig.key(Key::Enter);
    rig.key(Key::Other, false, "F10");
    check(iequals(rig.value("map"), "E") && rig.value("menu_key") == "F10", "the menu key is reserved");
}

RE_TEST(launcher_ui_mods) {
    Rig rig;
    rig.open("mods");
    std::vector<Picture> s = states(rig, "mod:0", 60);
    rig.view.focus("mod:0");
    rig.key(Key::Space);
    check(rig.game->mods.list()[0].enabled, "Space switches a mod on");
    rig.view.focus("mod:2");
    rig.key(Key::Space);
    rig.away();
    screen(rig, "page-mods-on");  // on, with a problem, and who wins

    rig.view.focus("mod:0");
    rig.key(Key::Down, true);
    check(rig.game->mods.list()[1].info.name == "Brighter Lamps", "Shift+Down moves the mod down");
    check(rig.view.focused() == "mod:1", "the focus goes with it, is " + rig.view.focused());
    rig.key(Key::Up, true);
    check(rig.game->mods.list()[0].info.name == "Brighter Lamps", "Shift+Up moves it back");

    // drag the first one to the bottom by its disk
    const Rect from = rig.box("grab:0"), to = rig.box("mod:2");
    rig.view.pointer(Pointer::Down, from.cx(), from.cy());
    rig.view.pointer(Pointer::Move, from.cx(), rig.box("mod:1").cy());
    rig.view.pointer(Pointer::Move, from.cx(), to.cy());
    s.push_back(around(rig, "mod:2", 60));  // while dragged
    rig.view.pointer(Pointer::Up, from.cx(), to.cy());
    check(rig.game->mods.list()[2].info.name == "Brighter Lamps", "dragged to the end");

    for (const Picture& p : states(rig, "up:1")) s.push_back(p);
    s.push_back(around(rig, "up:0"));  // the top one cannot go up
    for (const Picture& p : states(rig, "install")) s.push_back(p);
    expect("mods", stack(s));
}

RE_TEST(launcher_ui_button_and_job) {
    Rig rig;
    rig.open("online");
    std::vector<Picture> s;
    s.push_back(around(rig, "c:ping", 8, 8, 200, 30));  // off, says why
    rig.set("online", "1");
    for (const Picture& p : states(rig, "c:ping")) s.push_back(p);
    rig.click("c:ping");
    for (int i = 0; i < 2000 && !rig.game->reported; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    rig.view.tick(0.02);
    rig.away();
    s.push_back(around(rig, "c:ping", 8, 16, 250, 16));  // running: Stop, the disc, what happens
    rig.view.focus("c:server");
    rig.key(Key::Enter);
    rig.type("x");
    check(rig.value("server") == "harbor.example.org", "nothing changes while a job runs");
    rig.click("c:ping");  // Stop
    for (int i = 0; i < 2000; ++i) {
        rig.view.tick(0.02);
        rig.view.render();
        rig.view.focus("c:server");
        rig.key(Key::Enter);
        rig.type("x");
        if (rig.value("server") != "harbor.example.org") break;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(rig.value("server") == "harbor.example.orgx", "after the job the fields work again");
    expect("button", stack(s));
}

RE_TEST(launcher_ui_progress_and_message) {
    Rig rig;
    rig.set("online", "1");
    rig.open("online");
    const Rect downloads{160, 380, 460, 135}, group{720, 155, 400, 135};  // on the Online and the Workshop page
    std::vector<Picture> s;
    for (const char* at : {"0", "0.65", "1"}) {
        rig.set("charts", at);
        s.push_back(crop(rig.view.render(), downloads));
    }
    rig.open("workshop");
    rig.click("c:check");
    check(rig.value("check_report") == "All files are there.", "the button reports");
    rig.away();
    s.push_back(crop(rig.view.render(), group));
    expect("progress", stack(s));
}

RE_TEST(launcher_ui_custom_control) {
    Rig rig;
    rig.open("game");
    std::vector<Picture> s = states(rig, "c:lamp");
    rig.view.focus("c:lamp");
    rig.key(Key::Right);
    check(rig.value("lamp") == "green", "Right takes the next colour, is " + rig.value("lamp"));
    const Rect box = rig.box("c:lamp");
    rig.view.pointer(Pointer::Down, box.x + 92, box.cy());
    rig.view.pointer(Pointer::Up, box.x + 92, box.cy());
    check(rig.value("lamp") == "white", "a click takes the colour under it, is " + rig.value("lamp"));
    rig.away();
    s.push_back(around(rig, "c:lamp"));
    expect("custom", stack(s));
}

RE_TEST(launcher_ui_buttons_tabs_pieces) {
    Rig rig;
    std::vector<Picture> pieces = states(rig, "page:sound", 12, 14, 14, 14);
    expect("piece", stack(pieces));
    std::vector<Picture> buttons = states(rig, "save");
    for (const Picture& p : states(rig, "exit")) buttons.push_back(p);
    rig.open("picture");
    for (const char* item : {"close", "defaults:picture"})
        for (const Picture& p : states(rig, item)) buttons.push_back(p);
    expect("buttons", stack(buttons));
    std::vector<Picture> tabs = states(rig, "tab:sound");
    tabs.push_back(around(rig, "tab:picture"));
    expect("tabs", stack(tabs));
    std::vector<Picture> search = states(rig, "search");
    rig.key(Key::Search);
    rig.type("vol");
    search.push_back(around(rig, "search"));
    expect("search", stack(search));
}

RE_TEST(launcher_ui_play_star) {
    Rig rig;
    std::vector<Picture> s = states(rig, "play", 26, 26, 26, 26);
    rig.game->missing = "Files missing: lantern.dat";
    rig.game->recheck();
    rig.view.refresh();
    rig.away();
    s.push_back(around(rig, "play", 26, 26, 26, 26));
    expect("play", stack(s));
}

// ---- screens ----

RE_TEST(launcher_ui_screens) {
    for (const char* page : {"", "game", "picture", "sound", "controls", "online", "mods", "workshop"}) {
        Rig rig(1180, 740, 0.5f);
        if (*page) rig.open(page);
        rig.away();
        screen(rig, std::string("screen-") + (*page ? page : "main"));
    }
    {
        Rig rig(640, 480);
        screen(rig, "small-main");
        check(!rig.view.item_box("page:workshop") || rig.box("page:workshop").bottom() < rig.box("save").y,
              "all pieces fit above the foot");
        rig.open("game");
        screen(rig, "small-game");
        check(rig.view.item_box("play").has_value(), "Play stays in the foot of a small window");
        check(rig.box("save").right() <= 640, "Save stays in the window");
    }
    {
        Rig rig(640, 480);
        rig.game->texts.language = "de";
        rig.view.refresh();
        screen(rig, "small-main-de");
    }
    {
        Rig rig(640, 480, 2);  // high DPI: the same layout, twice the pixels
        const Canvas& c = rig.view.render();
        check(c.width() == 1280 && c.height() == 960, "size at 200 %");
        expect("dpi", crop(c, {0, 0, 640, 480}));
    }
}

// A message lay on Save and under Play once: it keeps clear of every button, in both views and sizes.
RE_TEST(launcher_ui_message_place) {
    const std::string texts[] = {
        "Saved.", "The setting \"Window size\" was not understood: type it like 1600 x 1000, with a cross between."};
    for (const bool small : {false, true})
        for (const char* page : {"", "game"})
            for (const char* language : {"en", "de"})
                for (const std::string& text : texts) {
                    Rig rig(small ? 640 : 1180, small ? 480 : 740);
                    rig.game->texts.language = language;
                    rig.view.refresh();
                    if (*page) rig.open(page);
                    rig.view.message(text == texts[0] ? Severity::Ok : Severity::Warning, text);
                    rig.view.render();
                    const std::string where =
                        std::string(small ? "small " : "large ") + page + " " + language + ": " + text.substr(0, 6);
                    const std::optional<Rect> at = rig.view.notice_box();
                    check(at.has_value(), "a message is shown, " + where);
                    if (!at) continue;
                    check(at->x >= 0 && at->right() <= float(small ? 640 : 1180) && at->y >= 0, "inside, " + where);
                    for (const char* button : {"save", "play", "exit", "close"}) {
                        const std::optional<Rect> r = rig.view.item_box(button);
                        if (!r) continue;
                        const Rect both = at->intersect(*r);
                        check(both.w <= 0 || both.h <= 0, std::string("clear of ") + button + ", " + where);
                    }
                }
}

RE_TEST(launcher_ui_messages) {
    Rig rig(1180, 740, 0.5f);
    rig.view.message(Severity::Ok, "Saved.");
    screen(rig, "message");
    {
        Rig page(1180, 740, 0.5f);
        page.open("game");
        page.view.message(Severity::Ok, "Saved.");
        screen(page, "message-page");
    }
    rig.view.tick(5);
    rig.view.message(Severity::Error, "The game could not be started: access denied.");
    screen(rig, "dialog-problem");
    check(rig.view.focused() == "dlg:0", "the dialog has the focus");
    rig.key(Key::Escape);
    check(!rig.view.item_box("dlg:0") && rig.view.focused().empty(), "Esc closes it, the focus goes back");

    int pumps = 0;
    Host host;
    host.pump = [&] {
        if (++pumps == 1) {
            screen(rig, "dialog-question");
            rig.key(Key::Right);
            rig.key(Key::Enter);
        }
        return pumps < 100;
    };
    rig.view.set_host(host);
    const std::string question = "The mod folder \"brighter-lamps\" already exists. Overwrite?";
    check(rig.view.ask(question, {"Cancel", "Overwrite"}, 0) == 1, "the second button answers 1");
    pumps = 0;
    host.pump = [&] {
        rig.key(Key::Escape);
        return ++pumps < 100;
    };
    rig.view.set_host(host);
    check(rig.view.ask(question, {"Cancel", "Overwrite"}, 0) == 0, "Esc is the safe answer");
}

RE_TEST(launcher_ui_blocked) {
    Rig rig(1180, 740, 0.5f);
    rig.game->missing = "Files missing: lantern.dat";
    rig.game->recheck();
    rig.view.refresh();
    rig.away();
    screen(rig, "screen-missing");
    rig.click("play");
    check(rig.game->started.empty(), "no start without the game");
    screen(rig, "screen-missing-play");
    rig.click("reason");
    check(rig.view.focused() == "c:game_dir", "the reason leads to the folder, is " + rig.view.focused());

    rig.game->missing.clear();
    rig.game->recheck();
    rig.view.tick(5);  // the message of the click above is gone
    rig.set("fps", "5000");
    rig.open("game");
    rig.away();
    screen(rig, "screen-invalid");  // the problem of another page, at the foot
    rig.key(Key::Play);
    check(rig.game->started.empty(), "a wrong value keeps Play off");
}

// ---- what keys and mouse do ----

RE_TEST(launcher_ui_walk) {
    Rig rig;
    check(rig.view.focused().empty(), "nothing has the focus at the start");
    rig.key(Key::Enter);
    check(rig.view.focused() == "page:game", "Enter finds the first piece, is " + rig.view.focused());
    rig.key(Key::Right);
    check(rig.view.focused() == "page:picture", "right, is " + rig.view.focused());
    rig.key(Key::Down);
    check(rig.view.focused() == "page:controls", "down, is " + rig.view.focused());
    rig.key(Key::Left);
    rig.key(Key::Left);
    check(rig.view.focused() == "play", "left of the pieces lies Play, is " + rig.view.focused());
    rig.view.focus("page:controls");
    rig.key(Key::Enter);
    check(rig.view.item_box("close").has_value(), "Enter opens the page");
    rig.key(Key::PageDown);
    rig.key(Key::PageDown);
    const std::string on_third = rig.view.focused();
    check(rig.view.item_box(on_third).has_value(), "PgDn keeps a focus");
    rig.key(Key::Escape);
    check(rig.view.item_box("save") && !rig.view.item_box("close"), "Esc goes back to the main view");
    check(rig.view.focused().rfind("page:", 0) == 0, "back on the piece, is " + rig.view.focused());

    // The spine beside a page goes back with a click, the keyboard has Esc and the button for it.
    check(!rig.view.item_box("spine"), "no spine beside the picture");
    rig.open("sound");
    check(rig.view.item_box("spine").has_value(), "a page has the spine beside it");
    const std::vector<std::string> on_page = rig.view.items();
    check(std::find(on_page.begin(), on_page.end(), "spine") == on_page.end(), "the spine takes no focus");
    check(rig.box("save").right() < rig.box("play").x, "Save stays clear of Play");
    rig.click("spine");
    check(rig.view.item_box("page:sound").has_value(), "a click on the spine goes back");

    // Every control of every page is reached with Tab, and the focus stays visible.
    for (const Page& page : rig.game->model.visible_pages()) {
        if (page.id.empty()) continue;
        rig.open(page.id);
        const std::vector<std::string> items = rig.view.items();
        std::vector<std::string> seen;
        for (size_t i = 0; i < items.size(); ++i) {
            rig.key(Key::Tab);
            const std::string now = rig.view.focused();
            if (std::find(seen.begin(), seen.end(), now) == seen.end()) seen.push_back(now);
        }
        check(seen.size() == items.size(), "Tab reaches everything on " + page.id);
    }

    rig.open("sound");
    rig.key(Key::Search);
    rig.type("bright");
    check(rig.view.item_box("c:brightness").has_value(), "search finds a setting of another page");
    rig.key(Key::Down);
    check(rig.view.focused() == "c:brightness", "down from the search, is " + rig.view.focused());
}

RE_TEST(launcher_ui_small_window_scrolls) {
    Rig rig(640, 480);
    rig.open("controls");
    rig.view.focus("defaults:controls");
    const Rect before = rig.box("defaults:controls");
    check(before.bottom() <= rig.box("save").y, "the focused row scrolls into view");
    rig.view.wheel(320, 240, 100);
    rig.view.render();
    check(rig.box("defaults:controls").y >= before.y, "the wheel scrolls back");
}

RE_TEST(launcher_ui_play_and_close) {
    Rig rig;
    rig.set("keeper", "Grace");
    rig.click("play");
    check(!rig.game->started.empty(), "Play starts the game");
    check(std::find(rig.game->started.begin(), rig.game->started.end(), "Grace") != rig.game->started.end(),
          "with the settings");
    check(!rig.view.closing(), "an unattended run stays for the next step");

    Rig keys;
    keys.key(Key::Play);
    check(!keys.game->started.empty(), "Ctrl+Enter and Start play too");
    keys.key(Key::Escape);
    check(keys.view.closing(), "Esc on the main view leaves");
}

RE_TEST(launcher_ui_switches) {
    Rig rig(1180, 740, 1, {"-tab", "mods", "-select", "1"});
    check(!rig.game->run_switches().has_value() || rig.view.item_box("mod:1").has_value(), "-tab opens the page");
    rig.view.render();
    check(rig.view.focused() == "mod:1", "-select marks the row, is " + rig.view.focused());
    const std::string shot = join_path(rig.dir, "shot.png");
    check(rig.view.screenshot(shot), "-shot writes a picture");
    Picture p;
    check(load_png(shot, &p) && p.width == 1180 && p.height == 740, "of the window's size");
}

RE_TEST(launcher_ui_window_size_is_kept) {
    const std::string file = join_path(join_path(executable_dir(), "launcher ui test"), "launcher-window.ini");
    check(write_file(file, "; mine\n[window]\nsize = nonsense\n"), "write");
    WindowSize size = load_window_size(file);
    check(size.width == 0 && size.height == 0 && !size.maximized, "nonsense: the normal size");
    check(save_window_size(file, {1402, 873, true}), "save");
    size = load_window_size(file);
    check(size.width == 1402 && size.height == 873 && size.maximized, "the size comes back");
    std::string text;
    check(read_file(file, &text) && text.find("; mine") != std::string::npos, "foreign lines stay");
    size = load_window_size(file + ".missing");
    check(size.width == 0 && !size.maximized, "no file: the normal size");
}

RE_TEST(launcher_ui_theme_and_png) {
    for (const std::string& problem : theme_problems(lantern::theme())) check(false, "sample theme: " + problem);
    for (const std::string& problem : theme_problems(Theme{})) check(false, "default theme: " + problem);
    Theme bad;
    bad.on_play = bad.play;
    check(theme_problems(bad).size() == 1, "unreadable Play is reported");

    Picture p{3, 2, {0xFFFF0000u, 0x80008000u, 0x00000000u, 0xFF0000FFu, 0xFF102030u, 0xFFFFFFFFu}};
    const std::string png = encode_png(p);
    Picture back;
    check(decode_png(png.data(), png.size(), &back) && back.width == 3 && back.height == 2 && back.argb == p.argb,
          "PNG keeps every pixel");
    check(!decode_png(png.data(), png.size() / 2, &back), "half a file is no picture");
}

}  // namespace

RE_TEST(launcher_ui_scrolls_without_drawing_each_event) {
    Rig rig(640, 300);
    rig.open("workshop");
    const std::string last = "defaults:workshop";
    const Rect before = rig.box(last);
    for (int i = 0; i < 50; ++i) {
        rig.view.wheel(320, 240, -0.1f);
        rig.view.pointer(Pointer::Move, 320, 240 + float(i % 2));
        check(rig.view.item_box(last).value_or(Rect{}).y == before.y,
              "neither wheel nor move draws, the next frame shows them all");
    }
    check(rig.view.dirty(), "a frame is asked for");
    check(rig.box(last).y < before.y - 50, "all events count");
}

RE_TEST(launcher_ui_scroll_bar_is_dragged) {
    Rig rig(640, 480);
    rig.open("workshop");
    const std::string last = "defaults:workshop";
    const Rect bar = rig.box("scrollbar"), before = rig.box(last);
    rig.view.pointer(Pointer::Down, bar.cx(), bar.y + 10);
    check(rig.box(last).y == before.y, "holding the thumb does not move the page");
    rig.view.pointer(Pointer::Move, bar.cx() - 100, bar.bottom() + 50);  // beside the bar, still held
    check(rig.box(last).bottom() <= bar.bottom(), "dragged down to the end");
    rig.view.pointer(Pointer::Move, bar.cx(), bar.y + 10);
    check(rig.box(last).y == before.y, "and back to the top");
    rig.view.pointer(Pointer::Up, bar.cx(), bar.y + 10);
    rig.view.pointer(Pointer::Move, bar.cx(), bar.bottom());
    check(rig.box(last).y == before.y, "released");
    rig.view.pointer(Pointer::Down, bar.cx(), bar.bottom() - 2);
    rig.view.pointer(Pointer::Up, bar.cx(), bar.bottom() - 2);
    check(rig.box(last).bottom() <= bar.bottom(), "a press beside the thumb takes it there");
}

RE_TEST(launcher_ui_fast_paths_draw_the_same) {
    const auto farthest = [](const Canvas& a, const Canvas& b) {
        int most = 0;
        for (int i = 0; i < a.width() * a.height() * 4; ++i)
            most = std::max(most, std::abs(int((a.data()[i / 4] >> (i % 4 * 8)) & 0xFF) -
                                           int((b.data()[i / 4] >> (i % 4 * 8)) & 0xFF)));
        return most;
    };
    Canvas straight(60, 40), traced(60, 40);
    for (Canvas* c : {&straight, &traced}) {
        c->clear(rgb(0x204060));
        c->transform(Matrix::scale(1.5f, 1.5f));
    }
    for (const Rect& r : {Rect{1, 1, 20.5f, 9.3f}, Rect{5.2f, 12.1f, 0.3f, 8}, Rect{30, 3, 20, 30}, Rect{-4, 20, 9, 2}})
        for (const Color c : {rgb(0xFFD020), with_alpha(rgb(0xFF0000), 90)}) {
            straight.rect(r, c);
            traced.fill(rect_contour(r), c);
        }
    check(farthest(straight, traced) <= 1, "a box between the pixels looks like the traced one");

    Picture p{16, 16, {}};
    for (int i = 0; i < 256; ++i) p.argb.push_back(static_cast<uint32_t>(i) * 0x01030507u);
    Canvas first(60, 40), third(60, 40);
    first.clear(rgb(0x101010)), third.clear(rgb(0x101010));
    first.image(p, {3.3f, 2.1f, 40, 30});
    for (int i = 0; i < 3; ++i) third.clear(rgb(0x101010)), third.image(p, {3.3f, 2.1f, 40, 30});
    check(farthest(first, third) == 0, "a kept picture is the same");
    p.argb[0] = p.argb[1] = 0xFFFFFFFFu;  // another picture at the same address
    first.clear(rgb(0x101010)), third.clear(rgb(0x101010));
    Canvas fresh(60, 40);
    fresh.clear(rgb(0x101010));
    fresh.image(p, {3.3f, 2.1f, 40, 30});
    third.image(p, {3.3f, 2.1f, 40, 30});
    check(farthest(fresh, third) == 0, "a changed picture is not taken from the kept one");
}
