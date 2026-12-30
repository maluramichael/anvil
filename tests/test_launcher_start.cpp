// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What the launcher does when the game ends right after Play: the sample launcher in its real view, without a window,
// starts a real program (launcher_start_game.cpp). The cases call tick() as the loop of the window does.
#include <functional>
#include <string>
#include <vector>

#include "lantern.h"
#include "re/clock.h"
#include "re/file.h"
#include "re/launcher/system.h"
#include "re/test.h"

namespace {

using re::test::check;
using namespace re::launcher;

const char* const kShort = "The game ended right after the start.";
const char* const kLong = "The game ended right after the start. The log says why: ";
constexpr int kLimitMs = 20000;  // for a slow machine, no case waits that long

void same(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + " (\"" + got + "\", wanted \"" + want + "\")");
}

// The real view, it also writes down what it is told.
struct RecordingView : ui::BoxView {
    RecordingView() : BoxView(lantern::theme()) {}
    std::vector<std::string> messages, actions;

    void message(Severity severity, const std::string& text) override {
        messages.push_back(text);
        BoxView::message(severity, text);
    }
    void offer(Severity severity, const std::string& text, const std::string& action,
               const std::function<void()>& act) override {
        check(severity == Severity::Error && act != nullptr, "an error with something to do");
        messages.push_back(text);
        actions.push_back(action);
        BoxView::offer(severity, text, action, act);
    }
};

struct StartGame : lantern::Lantern {
    using Lantern::Lantern;
    std::vector<std::string> args;
    std::vector<Run> runs;

protected:
    FolderState check_folder(const std::string&) override { return {true, Severity::Ok, "Ready to play."}; }
    std::vector<std::string> arguments() override { return args; }
    RunResult run_engine(const Run& r) override {
        runs.push_back(r);
        return Lantern::run_engine(r);
    }
};

struct Rig {
    std::string dir =
        join_path(join_path(executable_dir(), "launcher start test"), std::to_string(re::high_res_counter()));
    RecordingView view;
    StartGame game;

    // The game ends with `code` after `live_ms`; the launcher watches it for `watch_ms`.
    Rig(int code, int live_ms, int watch_ms, const std::string& log = "", std::vector<std::string> switches = {})
        : game(info(log), view) {
        set_env("ANVILTEST_START_BACKGROUND", "");
        make_dirs(dir);
        view.attach(game);
        check(game.start_watch_ms == kStartWatchMs, "the view turns the watch on");
        game.start_watch_ms = watch_ms;
        switches.insert(switches.end(), {"-data", dir});
        game.start(dir, switches);
        game.texts.language = "en";
        game.args = {std::to_string(code), std::to_string(live_ms), end_file()};
        view.set_motion(false);
        view.render();
    }
    ~Rig() { set_env("ANVILTEST_START_BACKGROUND", ""); }
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    static Info info(const std::string& log) {
        Info i = lantern::info();
        i.id = "anvil-launcher-start-test";
        i.env_prefix = "ANVILTEST_START";
        i.engines = {join_path(ANVIL_TEST_GAME_DIR, "anvil_test_game")};
        i.log_file = log;
        return i;
    }
    std::string end_file() const { return join_path(dir, "end.txt"); }

    // Ticks like the window until `done`; false after the limit.
    bool until(const std::function<bool()>& done) {
        const double start = re::now_seconds();
        while (!done()) {
            if (re::now_seconds() - start > kLimitMs / 1000.0) return false;
            view.tick(0.01);
            re::sleep_ms(5);
        }
        return true;
    }
    void ticks(int count) {
        for (int i = 0; i < count; ++i) view.tick(0.01), re::sleep_ms(5);
    }
};

}  // namespace

RE_TEST(launcher_start_error_names_the_log) {
    Rig rig(3, 0, kLimitMs, "game.log");
    check(rig.game.play(), "the game starts");
    check(!rig.view.closing(), "the launcher does not close yet");
    check(rig.until([&] { return !rig.view.messages.empty(); }), "a message comes");
    same(rig.view.messages.empty() ? "" : rig.view.messages[0], kLong + join_path(rig.dir, "game.log"), "sentence");
    check(rig.view.actions == std::vector<std::string>{"Open the log"}, "with a button for the log");
    check(rig.game.engine_exit_code() == 3, "the exit code of the game");
    rig.ticks(5);
    check(rig.view.messages.size() == 1 && !rig.view.closing(), "one message, the launcher stays open");
    rig.view.render();
    check(rig.view.focused() == "dlg:0" && rig.view.item_box("dlg:1").has_value(), "Close and Open the log");
}

RE_TEST(launcher_start_error_without_log) {
    Rig rig(3, 0, kLimitMs);
    check(rig.game.play(), "the game starts");
    check(rig.until([&] { return !rig.view.messages.empty(); }), "a message comes");
    same(rig.view.messages.empty() ? "" : rig.view.messages[0], kShort, "sentence");
    check(rig.view.actions.empty() && !rig.view.closing(), "no button for a log, the launcher stays open");
}

RE_TEST(launcher_start_error_in_german) {
    const std::string path = join_path(executable_dir(), "my.log");
    Rig rig(3, 0, kLimitMs, path);
    rig.game.texts.language = "de";
    check(rig.game.play(), "the game starts");
    check(rig.until([&] { return !rig.view.messages.empty(); }), "a message comes");
    const std::string text = rig.view.messages.empty() ? "" : rig.view.messages[0];
    check(text.find("gleich nach dem Start beendet") != std::string::npos, "German: " + text);
    check(text.find(": " + path) != std::string::npos, "an absolute path stays as it is");
    check(rig.view.actions == std::vector<std::string>{"Protokoll \xC3\xB6"
                                                       "ffnen"},
          "German button");
}

RE_TEST(launcher_start_normal_end) {
    Rig rig(0, 0, kLimitMs, "game.log");
    check(rig.game.play(), "the game starts");
    check(rig.until([&] { return rig.view.closing(); }), "the launcher closes");
    check(rig.view.messages.empty(), "without a message");
}

RE_TEST(launcher_start_long_game_lives_on) {
    Rig rig(3, 1500, 150, "game.log");
    check(rig.game.play(), "the game starts");
    check(rig.game.play() && rig.game.runs.size() == 1, "Play pressed twice starts one game");
    check(rig.until([&] { return rig.view.closing(); }), "the launcher closes after the watch");
    check(!file_exists(rig.end_file()), "while the game still runs");
    check(rig.until([&] { return file_exists(rig.end_file()); }), "the game is not killed");
    rig.ticks(20);
    check(rig.view.messages.empty(), "an error after the watch gives no message");
}

RE_TEST(launcher_start_stays_open_for_unsaved_changes) {
    Rig rig(0, 0, kLimitMs);
    check(rig.game.play(), "the game starts");
    rig.game.set("keeper", "Grace");
    check(rig.until([&] { return file_exists(rig.end_file()); }), "the game ends");
    rig.ticks(60);
    check(!rig.view.closing() && rig.game.model.dirty(), "the change of the person is not lost");
}

RE_TEST(launcher_start_without_a_watch) {
    Rig rig(3, 0, 0, "game.log");
    check(rig.game.play() && rig.view.closing(), "a view that does not tick closes at once");
    check(!rig.game.runs.empty() && !rig.game.runs[0].watch, "nothing is watched");
}

RE_TEST(launcher_start_unattended) {
    Rig rig(3, 0, kLimitMs, "game.log", {"-background", "-play"});
    check(rig.game.run_switches() == 3, "-play hands the exit code on");
    check(!rig.game.runs.empty() && rig.game.runs[0].wait && !rig.game.runs[0].watch, "it waits as before");
    rig.ticks(5);
    check(rig.view.messages.empty() && !rig.view.closing(), "no message, no window action");
}

RE_TEST(launcher_start_offer) {
    ui::BoxView view(lantern::theme());
    lantern::Lantern launcher(Rig::info(""), view);
    view.attach(launcher);
    int opened = 0;
    const auto press = [&](ui::Key key) {
        ui::KeyInput input;
        input.key = key;
        view.key(input);
        view.render();
    };
    view.offer(Severity::Error, "text", "Open", [&] { ++opened; });
    press(ui::Key::Enter);
    check(opened == 0 && !view.item_box("dlg:0"), "Close only closes");
    view.offer(Severity::Error, "text", "Open", [&] { ++opened; });
    press(ui::Key::Escape);
    check(opened == 0 && !view.item_box("dlg:0"), "Esc too");
    view.offer(Severity::Error, "text", "Open", [&] { ++opened; });
    press(ui::Key::Right);
    press(ui::Key::Enter);
    check(opened == 1 && !view.item_box("dlg:0"), "the second button acts and closes");
}

RE_TEST(launcher_start_view_without_buttons) {
    struct Plain : View {
        std::string said;
        void refresh() override {}
        void show(const std::string&, const std::string&) override {}
        void message(Severity, const std::string& text) override { said = text; }
        int ask(const std::string&, const std::vector<std::string>&, int fallback) override { return fallback; }
        std::string pick(PathKind, const std::string&, const std::string&, const std::string&) override { return {}; }
        bool screenshot(const std::string&) override { return false; }
        void close() override {}
    } view;
    view.offer(Severity::Error, "plain sentence", "Open", [] {});
    same(view.said, "plain sentence", "a view of a game shows the sentence");
}
