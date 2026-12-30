// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The setup program: its command line, and the setup of samples/setup from the outside, silent and with its window in
// background mode. Everything goes below a test root beside the test program, nothing into the profile of the user.
#ifdef _WIN32
#include <windows.h>
#endif

#include <string>
#include <utility>
#include <vector>

#include "../src/setup/parts.h"
#include "re/setup.h"
#include "re/test.h"

#ifdef _WIN32
#include "../src/setup/resource.h"
#include "re/clock.h"
#include "re/file.h"
#include "re/ini.h"
#include "re/launcher/command.h"
#include "re/launcher/system.h"
#include "re/png.h"
#include "setup_window.h"
#endif

namespace {

using namespace re::setup;
using re::test::check;

void same(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + " (\"" + got + "\", wanted \"" + want + "\")");
}

}  // namespace

RE_TEST(setup_run_options) {
    Spec spec;
    spec.extra_switches = {"/movies", "/lang"};
    const auto parse = [&](const std::vector<std::string>& args) { return detail::parse_options(args, spec); };
    detail::Options o = parse({"/S", "/game", "C:/My Games/x/", "/dir", "D:\\a\"", "/desktop", "/force", "/MOVIES",
                               "E:\\", "/testroot", "C:\\t"});
    check(o.silent && o.choice.desktop && o.choice.force && !o.uninstall && !o.background, "flags");
    same(o.choice.game, "C:\\My Games\\x", "game folder");
    same(o.dir, "D:\\a", "a quote the last backslash kept");
    same(o.test_root, "C:\\t", "test root");
    check(o.choice.extra.size() == 1 && o.choice.extra["/movies"] == "E:\\",
          "switch of the game, spelled as in the Spec");
    check(o.ignored.empty() && o.without_value.empty(), "nothing is left over");

    o = parse({"-s", "-uninstall", "/typo", "stray", "", "S"});
    check(o.silent && o.uninstall, "with a minus and in lower case");
    check(o.ignored == std::vector<std::string>({"/typo", "stray", "", "S"}), "unknown ones are named");

    o = parse({"/shot", "a.png"});
    check(o.background && !o.quit && o.shot == "a.png", "a picture means background mode");
    check(parse({"-quit"}).background && parse({"-background"}).background, "so do the other test switches");

    same(parse({"/S", "/testroot"}).without_value, "/testroot", "a value is missing at the end");
    same(parse({"/testroot", "", "/S"}).without_value, "/testroot", "an empty value");
    check(parse({"/testroot", "", "/S"}).silent, "and the switches after it still count");
}

RE_TEST(setup_run_finds_the_game) {
    Spec spec;
    std::vector<std::string> asked;
    spec.check = [&](const std::string& game) {
        asked.push_back(game);
        return GameCheck{game == "C:\\old" ? GameState::Unknown : GameState::Missing, "text"};
    };
    check(detail::check_game(spec, "").state == GameState::Missing, "no folder");
    check(detail::check_game(spec, "Games").state == GameState::Missing, "a relative folder");
    check(asked.empty(), "the game is not asked about those");
    same(detail::find_game(spec, "C:\\gone"), "C:\\gone", "without likely folders the last one stays");
    spec.likely_folders = [] { return std::vector<std::string>{"", "C:\\none", "C:/old/", "C:\\old2"}; };
    same(detail::find_game(spec, "C:\\gone"), "C:\\old", "the first likely one with a game in it");
    same(detail::find_game(spec, "C:\\old"), "C:\\old", "the last one if the game is still there");
    spec.likely_folders = [] { return std::vector<std::string>{"C:\\none"}; };
    same(detail::find_game(spec, "C:\\gone"), "C:\\gone", "no likely one has a game");
}

#ifdef _WIN32
namespace {

using re::file_exists;
using re::join_path;
using namespace re::test_setup;

const char* const kInstalled[] = {"lantern-engine.exe", "lantern-launcher.exe", "LICENSE.txt", "lantern-setup.exe"};

std::string content(const std::string& path) {
    std::string text;
    return re::read_file(path, &text) ? text : "(missing)";
}

// lantern-setup.exe with a fresh test root (an umlaut and a space in it) and a folder with the "game".
struct Lantern {
    std::string base =
        join_path(join_path(re::executable_dir(), "setup r\xc3\xbcn"), std::to_string(re::high_res_counter()));
    std::string root = join_path(base, "root"), game = join_path(base, "The Game");
    Places places;

    Lantern() {
        Spec spec;
        spec.name = "lantern";
        spec.menu_folder = "Lantern Harbor";
        places = places_for(spec, "", root);
        known_game();
    }
    ~Lantern() {
        run({"/S", "/uninstall"});
        for (const std::string& dir : {places.install_dir, join_path(root, "own"), root, game, base}) {
            for (const std::string& name : re::list_dir(dir, false)) re::remove_file(join_path(dir, name));
            re::remove_dir(dir);
        }
        re::remove_dir(re::parent_dir(base));
    }
    Lantern(const Lantern&) = delete;
    Lantern& operator=(const Lantern&) = delete;

    void known_game() const {
        re::write_file(join_path(game, "lantern.dat"), std::string("Stands for the data of the game."));
    }
    void unknown_game() const { re::write_file(join_path(game, "lantern.dat"), std::string("another version")); }

    re::launcher::Run command(std::vector<std::string> args) const {
        args.insert(args.end(), {"/testroot", root});
        re::launcher::Run run;
        run.exe = ANVIL_TEST_LANTERN_SETUP;
        run.args = std::move(args);
        run.wait = true;
        run.timeout_ms = 60000;
        return run;
    }
    int run(const std::vector<std::string>& args) const { return re::launcher::run(command(args)).exit_code; }
    std::string in_dir(const std::string& name) const { return join_path(places.install_dir, name); }
    std::string menu_link() const { return join_path(places.menu_dir, "Lantern Harbor.lnk"); }
    std::string desktop_link() const { return join_path(places.desktop_dir, "Lantern Harbor.lnk"); }
    std::string value(const std::string& name) const { return detail::registry_text(places.apps_key, name); }
};

}  // namespace

RE_TEST(setup_run_silent) {
    const Lantern lantern;
    check(lantern.run({"/S"}) == 3, "without /game: 3");
    check(lantern.run({"/S", "/game", lantern.base}) == 3, "a folder without the game: 3");
    lantern.unknown_game();
    check(lantern.run({"/S", "/game", lantern.game}) == 2, "an unknown version: 2");
    check(!re::dir_exists(lantern.root), "nothing was installed");
    check(lantern.run({"/S", "/game", lantern.game, "/force"}) == 0, "an unknown version with /force: 0");
    lantern.known_game();
    check(lantern.run({"/S", "/game", lantern.game, "/desktop", "/player", "Ada"}) == 0, "installs: 0");

    for (const char* name : kInstalled) check(file_exists(lantern.in_dir(name)), std::string("installed: ") + name);
    check(content(lantern.in_dir("lantern-engine.exe")) == content(ANVIL_TEST_LANTERN_ENGINE), "the built engine");
    const std::string license = content(lantern.in_dir("LICENSE.txt"));
    check(license.find("Apache License") != std::string::npos && license.find("\r\n") != std::string::npos &&
              license.find("\r\r") == std::string::npos,
          "the licence with the line ends of Windows");
    check(file_exists(lantern.menu_link()) && file_exists(lantern.desktop_link()), "links");
    same(lantern.value("DisplayName"), "Lantern Harbor", "Apps entry");
    same(lantern.value("LanternDir"), lantern.game, "game folder in it");
    re::IniFile ini;
    ini.load(lantern.in_dir("lantern.ini"));
    same(ini.get("game", "folder").value_or(""), lantern.game, "game folder in the ini file");
    same(ini.get("game", "player").value_or(""), "Ada", "the value of the extra switch reached the hook");
    check(content(join_path(re::launcher::env_value("TEMP"), "lantern-setup.log")).find("Installing to ") !=
              std::string::npos,
          "the log");

    check(lantern.run({"/S", "/uninstall"}) == 0, "uninstalls: 0");
    for (const char* name : kInstalled) check(!file_exists(lantern.in_dir(name)), std::string("removed: ") + name);
    check(file_exists(lantern.in_dir("lantern.ini")), "the settings stay");
    check(!file_exists(lantern.menu_link()) && !file_exists(lantern.desktop_link()), "no link is left");
    same(lantern.value("DisplayName"), "", "no Apps entry");
}

RE_TEST(setup_run_other_folder) {
    const Lantern lantern;
    const std::string own = join_path(lantern.root, "own");
    check(lantern.run({"/S", "/game", lantern.game, "/dir", own}) == 0, "installs with /dir");
    check(file_exists(join_path(own, "lantern-engine.exe")), "into that folder");
    same(lantern.value("InstallLocation"), own, "and remembers it");
    check(!re::dir_exists(lantern.places.install_dir), "not into the default one");

    // As Windows does it: the installed copy removes itself.
    re::launcher::Run remove = lantern.command({});
    remove.args = re::launcher::split_command_line(lantern.value("QuietUninstallString"));
    if (remove.args.empty()) return check(false, "QuietUninstallString");
    remove.exe = remove.args.front();
    remove.args.erase(remove.args.begin());
    check(re::launcher::run(remove).exit_code == 0, "QuietUninstallString: 0");
    check(wait_for(10, [&] { return !file_exists(join_path(own, "lantern-setup.exe")); }), "the uninstaller is gone");
    check(re::list_dir(own, false) == std::vector<std::string>{"lantern.ini"}, "only the settings stay");
}

RE_TEST(setup_run_needs_a_test_root) {
    re::launcher::Run run;
    run.exe = ANVIL_TEST_LANTERN_SETUP;
    run.args = {"/S", "/uninstall", "/testroot"};
    run.wait = true;
    run.timeout_ms = 60000;
    check(re::launcher::run(run).exit_code == 1, "/testroot without a folder: 1, not the real profile");
}

RE_TEST(setup_run_picture) {
    const Lantern lantern;
    const std::string path = join_path(lantern.base, "window.png");
    check(lantern.run({"-background", "-shot", path, "-quit", "/game", lantern.game}) == 0, "takes a picture: 0");
    const std::string file = content(path);
    re::Pixels picture;
    std::string error;
    check(re::decode_png({reinterpret_cast<const uint8_t*>(file.data()), file.size()}, &picture, &error),
          "a PNG: " + error);
    check(picture.width > 300 && picture.height > 200, "size of the window");
    size_t other = 0;
    for (const uint32_t pixel : picture.argb) other += pixel != picture.argb.front();
    check(other > 1000, "something is drawn on it");
    check(!re::dir_exists(lantern.root), "nothing was installed");
    check(lantern.run({"-shot", join_path(lantern.base, "a:b.png"), "-quit"}) == 1, "a picture that cannot be written");
}

RE_TEST(setup_run_window) {
    const Lantern lantern;
    re::launcher::Run start = lantern.command({"-background", "/game", lantern.game});
    start.wait = false;
    start.timeout_ms = 0;
    start.watch = true;
    const re::launcher::RunResult program = re::launcher::run(start);
    const HWND window = setup_window(lantern.places.install_dir);
    check(window != nullptr, "the window");
    if (!window) return;
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    check(!MonitorFromWindow(window, MONITOR_DEFAULTTONULL), "outside of all screens");
    same(item_text(window, IDC_GAME), lantern.game, "the game folder of the command line");
    same(item_text(window, IDOK), "&Install", "button");
    check(enabled(window, IDOK) && !enabled(window, IDC_UNINSTALL), "ready to install, nothing to uninstall");
    set_item_text(window, IDC_GAME, lantern.base);
    check(!enabled(window, IDOK), "no game in the folder");
    check(item_text(window, IDC_STATUS).find("lantern.dat is missing") != std::string::npos, "and it says why");
    set_item_text(window, IDC_GAME, lantern.game);

    SendMessageW(window, WM_COMMAND, IDOK, 0);
    for (const char* name : kInstalled) check(file_exists(lantern.in_dir(name)), std::string("installed: ") + name);
    check(file_exists(lantern.desktop_link()), "desktop link, the box is ticked");
    same(item_text(window, IDOK), "&Update", "button after it");
    check(enabled(window, IDC_UNINSTALL), "can be uninstalled now");

    SendMessageW(window, WM_COMMAND, IDC_UNINSTALL, 0);
    check(!file_exists(lantern.in_dir("lantern-engine.exe")) && !file_exists(lantern.menu_link()), "uninstalled");
    const bool closed = wait_for(30, [&] { return program.ended().has_value(); });
    check(closed, "the window closes");
    if (!closed) end_process(process);
    check(program.ended().value_or(-1) == 0, "exit code 0");
}
#endif
