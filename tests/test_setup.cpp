// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The installer core. Everything goes below a test root beside the test program, nothing into the profile of the user.
#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#pragma warning(push)
#pragma warning(disable : 4091)  // a typedef without a name in the SDK 7.1A
#include <shlobj.h>
#pragma warning(pop)
#endif

#include <string>
#include <utility>
#include <vector>

#include "../src/setup/parts.h"
#include "re/setup.h"
#include "re/test.h"

#ifdef _WIN32
#include "../src/win_text.h"
#include "re/clock.h"
#include "re/com_ptr.h"
#include "re/file.h"
#include "re/ini.h"
#include "re/launcher/command.h"
#include "re/launcher/system.h"
#include "setup_window.h"
#endif

namespace {

using namespace re::setup;
using re::test::check;

void same(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + " (\"" + got + "\", wanted \"" + want + "\")");
}

}  // namespace

RE_TEST(setup_full_path) {
    for (const char* path : {"C:\\Games\\x", "c:/Games/x", "C:\\", "D:\\a b\\", "\\\\server\\share", "//server/share/x",
                             "C:\\Games\\.hidden", "C:\\Games\\a..b"})
        check(full_path(path), std::string("full: ") + path);
    for (const char* path : {"",
                             "Games",
                             "Games\\x",
                             "..\\x",
                             ".\\x",
                             "\\Games",
                             "/Games",
                             "C:",
                             "C:Games",
                             "1:\\x",
                             "C:\\Games\\..\\x",
                             "C:/Games/../x",
                             "C:\\.",
                             "C:\\Games\\.. \\x",
                             "\\\\",
                             "\\\\server",
                             "\\\\server\\",
                             "\\\\server\\..\\x",
                             "\\\\?\\C:\\Games",
                             "C:\\Games\\a\"b",
                             "C:\\Games\\D:\\x"})
        check(!full_path(path), std::string("not full: ") + path);
}

RE_TEST(setup_link_arguments) {
    const auto arguments = [](const std::string& text, const std::string& game) {
        return detail::link_arguments({"", "", text, false}, game);
    };
    same(arguments("-data {game}", "C:\\My Games\\x"), "-data \"C:\\My Games\\x\"", "a space needs quotes");
    same(arguments("-data {game} -w", "D:\\a b\\"), "-data \"D:\\a b\\\\\" -w", "the last backslash keeps the quote");
    same(arguments("{game} {game}", "C:\\a {game}"), "\"C:\\a {game}\" \"C:\\a {game}\"", "a folder with that name");
    same(arguments("-window", "C:\\x"), "-window", "nothing to put in");
}

RE_TEST(setup_places) {
    Spec spec;
    spec.name = "anvil-places";
    spec.menu_folder = "Anvil Places";
    const Places real = places_for(spec, "C:/Games/My Game/", "");
    same(real.install_dir, "C:\\Games\\My Game", "the chosen folder");
    same(real.apps_key, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\anvil-places", "Apps key");
    same(real.test_root, "", "no test root");
    same(places_for(spec, "Games", "").install_dir, "Games", "a relative folder stays for install to refuse");

    const std::string root = "C:\\Test Root";
    const Places test = places_for(spec, "", "C:/Test Root/");
    same(test.test_root, root, "test root");
    same(test.install_dir, root + "\\app", "install folder");
    same(test.menu_dir, root + "\\startmenu\\Anvil Places", "Start menu");
    same(test.desktop_dir, root + "\\desktop", "desktop");
    const std::string key = "Software\\anvil-setup-test\\";
    check(test.apps_key.compare(0, key.size(), key) == 0, "test key: " + test.apps_key);
    same(places_for(spec, "", "c:\\test root").apps_key, test.apps_key, "the same folder in another case, one key");
    check(places_for(spec, "", root + "2").apps_key != test.apps_key, "another folder, another key");
    same(places_for(spec, root + "\\own", root).install_dir, root + "\\own", "a chosen folder below the test root");
    for (const std::string& outside : {std::string("C:\\Games"), root + "2\\x", root + "\\..\\x", std::string("own")})
        same(places_for(spec, outside, root).install_dir, root + "\\app", "outside of the test root: " + outside);

    spec.menu_folder.clear();
    same(places_for(spec, "", root).menu_dir, root + "\\startmenu", "links directly in the Start menu");
}

RE_TEST(setup_uninstall_command) {
    Places places;
    same(detail::uninstall_command("C:\\a b\\setup.exe", places, false), "\"C:\\a b\\setup.exe\" /uninstall", "window");
    places.test_root = "C:\\t r";
    same(detail::uninstall_command("C:\\a\\setup.exe", places, true),
         "\"C:\\a\\setup.exe\" /uninstall /testroot \"C:\\t r\" /S", "silent, with the test root");
}

RE_TEST(setup_options) {
    Spec spec;
    spec.game_switch = "/rom";
    spec.options = {{"/lang", "", {{"english", "English"}, {"german", "Deutsch"}}, "german"},
                    {"/size", "", {{"small", "Small"}, {"big", "Big"}}, ""}};
    detail::Options o = detail::parse_options({"/ROM", "C:/my games/a.rom", "/game", "/LANG", "English"}, spec);
    same(o.choice.game, "C:\\my games\\a.rom", "the switch of the game has another name");
    check(o.ignored == std::vector<std::string>{"/game"}, "and the usual one means nothing");
    same(detail::choose_options(spec, &o.choice), "", "a value it knows");
    same(o.choice.extra["/lang"], "english", "given, spelled as in the Spec");
    same(o.choice.extra["/size"], "small", "without a fallback the first one");
    Choice none, wrong;
    same(detail::choose_options(spec, &none), "", "nothing given");
    same(none.extra["/lang"], "german", "the fallback");
    wrong.extra["/lang"] = "klingon";
    const std::string error = detail::choose_options(spec, &wrong);
    check(error.find("klingon") != std::string::npos && error.find("english german") != std::string::npos,
          "names the value and the choices: " + error);
}

#ifdef _WIN32
namespace {

using re::file_exists;
using re::join_path;
using re::detail::narrow;
using re::detail::widen;

constexpr int kEngine = 2000, kLauncher = 2001, kLicense = 2002;

std::string content(const std::string& path) {
    std::string text;
    return re::read_file(path, &text) ? text : "(missing)";
}

struct Shortcut {
    std::string target, arguments, working_dir, icon;
};

Shortcut read_shortcut(const std::string& path) {
    const bool started = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    Shortcut out;
    {
        re::ComPtr<IShellLinkW> link;
        re::ComPtr<IPersistFile> file;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                       reinterpret_cast<void**>(link.put()))) &&
            SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(file.put()))) &&
            SUCCEEDED(file->Load(widen(path).c_str(), STGM_READ))) {
            wchar_t text[1024] = {};
            int index = 0;
            if (link->GetPath(text, 1024, nullptr, 0) == S_OK) out.target = narrow(text);
            if (SUCCEEDED(link->GetArguments(text, 1024))) out.arguments = narrow(text);
            if (SUCCEEDED(link->GetWorkingDirectory(text, 1024))) out.working_dir = narrow(text);
            if (SUCCEEDED(link->GetIconLocation(text, 1024, &index))) out.icon = narrow(text);
        }
    }
    if (started) CoUninitialize();
    return out;
}

bool key_exists(const std::string& name) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, widen(name).c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    RegCloseKey(key);
    return true;
}

// Installs into a fresh folder with an umlaut and a space, and takes everything away at the end.
struct Rig {
    std::string root =
        join_path(join_path(re::executable_dir(), "setup t\xc3\xb6st"), std::to_string(re::high_res_counter()));
    Spec spec;
    Places places;
    Choice choice;
    std::string payload = "1", error;
    int hooks = 0;

    Rig() {
        spec.name = "anvil-rig";
        spec.display_name = "Anvil Rig";
        spec.publisher = "anvil";
        spec.version = "1.2.3";
        spec.engine = "rig.exe";
        spec.launcher = "rig launcher.exe";
        spec.uninstaller = "rig-setup.exe";
        spec.menu_folder = "Anvil Rig";
        spec.game_value = "RigDir";
        spec.files = {{kEngine, spec.engine}, {kLauncher, spec.launcher}, {kLicense, "LICENSE.txt"}};
        spec.links = {{"Rig", spec.launcher, "", false},
                      {"Rig (direct)", spec.engine, "-data {game}", false},
                      {"Rig", spec.launcher, "", true}};
        spec.remove = {"rig.log"};
        spec.after_install = [this](const Places&, const Choice&, const Progress& progress, std::string*) {
            progress.report(1, 2, "hook");
            ++hooks;
            return !progress.cancelled();
        };
        spec.after_uninstall = [this](const Places&) { --hooks; };
        choice.game = join_path(root, "The G\xc3\xa4me");
        re::make_dirs(choice.game);
        places = places_for(spec, "", root);
    }
    ~Rig() {
        uninstall(spec, places, nullptr, nullptr);
        for (const std::string& name : re::list_dir(places.install_dir, false)) re::remove_file(in_dir(name));
        for (const std::string& dir : {places.install_dir, choice.game, root, re::parent_dir(root)})
            re::remove_dir(dir);
    }
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    std::string in_dir(const std::string& name) const { return join_path(places.install_dir, name); }
    std::string menu_link(const std::string& name) const { return join_path(places.menu_dir, name + ".lnk"); }
    std::string desktop_link() const { return join_path(places.desktop_dir, "Rig.lnk"); }
    std::string value(const std::string& name) const { return detail::registry_text(places.apps_key, name); }

    bool install() {
        error.clear();
        const std::string engine = "engine " + payload, launcher = "launcher " + payload;
        return re::setup::install(
            spec, places, choice,
            [&](int id) {
                const std::string& bytes = id == kLauncher ? launcher : engine;
                return Blob{bytes.data(), bytes.size()};
            },
            &error);
    }
    bool uninstall_all() {
        bool own_copy_left = true;
        error.clear();
        const bool ok = uninstall(spec, places, &own_copy_left, &error);
        check(!own_copy_left, "the test does not run from the installed copy");
        return ok;
    }
};

// Open as a running program is: nobody may write or delete.
class Locked {
public:
    explicit Locked(const std::string& path)
        : file_(CreateFileW(widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)) {
        check(file_ != INVALID_HANDLE_VALUE, "lock " + path);
    }
    ~Locked() { CloseHandle(file_); }
    Locked(const Locked&) = delete;
    Locked& operator=(const Locked&) = delete;

private:
    HANDLE file_;
};

}  // namespace

RE_TEST(setup_install_and_uninstall) {
    Rig rig;
    rig.choice.desktop = true;
    check(rig.install(), "installs: " + rig.error);
    same(content(rig.in_dir("rig.exe")), "engine 1", "engine");
    same(content(rig.in_dir("rig launcher.exe")), "launcher 1", "launcher");
    check(file_exists(rig.in_dir("LICENSE.txt")), "licence");
    check(re::file_size(rig.in_dir("rig-setup.exe")) == re::file_size(detail::running_exe()), "copy of the setup");
    check(re::list_dir(rig.places.install_dir, false).size() == 4, "no other file is left");
    check(rig.hooks == 1, "after_install ran");

    const Shortcut menu = read_shortcut(rig.menu_link("Rig")), direct = read_shortcut(rig.menu_link("Rig (direct)"));
    same(menu.target, rig.in_dir("rig launcher.exe"), "target of the link");
    same(menu.working_dir, rig.places.install_dir, "its working folder");
    same(menu.icon, rig.in_dir("rig launcher.exe"), "its icon");
    same(direct.target, rig.in_dir("rig.exe"), "target of the direct link");
    same(direct.arguments, "-data \"" + rig.choice.game + "\"", "its arguments");
    same(read_shortcut(rig.desktop_link()).target, rig.in_dir("rig launcher.exe"), "target of the desktop link");

    same(rig.value("DisplayName"), "Anvil Rig", "DisplayName");
    same(rig.value("DisplayVersion"), "1.2.3", "DisplayVersion");
    same(rig.value("Publisher"), "anvil", "Publisher");
    same(rig.value("DisplayIcon"), rig.in_dir("rig launcher.exe"), "DisplayIcon");
    same(rig.value("InstallLocation"), rig.places.install_dir, "InstallLocation");
    same(rig.value("RigDir"), rig.choice.game, "game folder");
    const std::string command = '"' + rig.in_dir("rig-setup.exe") + "\" /uninstall /testroot \"" + rig.root + '"';
    same(rig.value("UninstallString"), command, "UninstallString");
    same(rig.value("QuietUninstallString"), command + " /S", "QuietUninstallString");

    re::write_file(rig.in_dir("rig.log"), std::string("log"));
    check(rig.uninstall_all(), "uninstalls: " + rig.error);
    check(rig.hooks == 0, "after_uninstall ran");
    for (const std::string& dir :
         {rig.places.install_dir, rig.places.menu_dir, re::parent_dir(rig.places.menu_dir), rig.places.desktop_dir})
        check(!re::dir_exists(dir), "gone: " + dir);
    check(!key_exists(rig.places.apps_key) && !key_exists(re::parent_dir(rig.places.apps_key)), "no key is left");
    check(rig.uninstall_all(), "a second uninstall finds nothing to do: " + rig.error);
}

RE_TEST(setup_update) {
    Rig rig;
    check(rig.install(), "installs: " + rig.error);
    check(!file_exists(rig.desktop_link()), "no desktop link without the wish");
    rig.payload = "2";
    rig.spec.version = "1.3.0";
    const std::string before = rig.choice.game;
    rig.choice.game = rig.root;
    // A setup copied from a CD is read-only, and so are its files.
    SetFileAttributesW(widen(rig.in_dir("rig-setup.exe")).c_str(), FILE_ATTRIBUTE_READONLY);
    SetFileAttributesW(widen(rig.in_dir("rig.exe")).c_str(), FILE_ATTRIBUTE_READONLY);
    check(rig.install(), "installs over it: " + rig.error);
    same(content(rig.in_dir("rig.exe")), "engine 2", "new engine");
    same(rig.value("DisplayVersion"), "1.3.0", "new version");
    same(rig.value("RigDir"), rig.root, "new game folder");
    same(read_shortcut(rig.menu_link("Rig (direct)")).arguments, "-data \"" + rig.root + '"', "in the link too");
    rig.choice.game.clear();
    check(rig.install(), "installs without a game folder: " + rig.error);
    same(rig.value("RigDir"), rig.root, "then the last one stays");
    rig.choice.game = before;
}

RE_TEST(setup_chosen_folder_is_found_again) {
    Rig rig;
    rig.places = places_for(rig.spec, join_path(rig.root, "my own"), rig.root);
    check(rig.install(), "installs: " + rig.error);
    same(places_for(rig.spec, "", rig.root).install_dir, join_path(rig.root, "my own"), "folder of the last time");
}

RE_TEST(setup_hook_removes_its_folder) {
    Rig rig;
    const std::string films = rig.in_dir("films");
    rig.spec.after_install = [&](const Places&, const Choice&, const Progress&, std::string*) {
        return re::write_file(join_path(films, "intro.dat"), std::string("film"));
    };
    rig.spec.after_uninstall = [&](const Places&) {
        re::remove_file(join_path(films, "intro.dat"));
        re::remove_dir(films);
    };
    check(rig.install() && re::dir_exists(films), "installs: " + rig.error);
    check(rig.uninstall_all() && !re::dir_exists(rig.places.install_dir), "the install folder goes too: " + rig.error);
}

RE_TEST(setup_keeps_files_of_the_player) {
    Rig rig;
    check(rig.install(), "installs: " + rig.error);
    re::write_file(rig.in_dir("save.dat"), std::string("save"));
    check(rig.uninstall_all(), "uninstalls: " + rig.error);
    same(content(rig.in_dir("save.dat")), "save", "the saved game stays");
    check(re::list_dir(rig.places.install_dir, false).size() == 1, "and nothing else");
}

RE_TEST(setup_program_in_use) {
    Rig rig;
    check(rig.install(), "installs: " + rig.error);
    rig.payload = "2";
    {
        const Locked launcher(rig.in_dir("rig launcher.exe"));
        check(!rig.install() && rig.error.find("rig launcher.exe") != std::string::npos, "install: " + rig.error);
        same(content(rig.in_dir("rig.exe")), "engine 1", "the engine is still the old one");
        check(!rig.uninstall_all() && rig.error.find("rig launcher.exe") != std::string::npos,
              "uninstall: " + rig.error);
        check(file_exists(rig.in_dir("rig.exe")) && file_exists(rig.menu_link("Rig")) && !rig.value("RigDir").empty(),
              "the installation is whole");
    }
    check(re::list_dir(rig.places.install_dir, false).size() == 4, "no temporary file is left");
    check(rig.install(), "installs when it is closed: " + rig.error);
}

RE_TEST(setup_refuses) {
    Rig rig;
    rig.places.install_dir = "Games";
    check(!rig.install() && !rig.error.empty(), "a relative folder: " + rig.error);
    check(!rig.uninstall_all(), "also for uninstall: " + rig.error);
    rig.places.install_dir = rig.choice.game;
    check(!rig.install() && !rig.error.empty(), "the folder of the game: " + rig.error);
    rig.places = places_for(rig.spec, "", rig.root);
    check(!re::setup::install(
              rig.spec, rig.places, rig.choice, [](int) { return Blob{}; }, &rig.error) &&
              rig.error.find("rig.exe") != std::string::npos,
          "a setup without its files: " + rig.error);
    check(!key_exists(rig.places.apps_key), "nothing is registered then");
    rig.spec.after_install = [](const Places&, const Choice&, const Progress&, std::string* text) {
        *text = "from the hook";
        return false;
    };
    check(!rig.install(), "a hook that fails");
    same(rig.error, "from the hook", "its text");
}

RE_TEST(setup_remembers_the_game) {
    Rig rig;
    rig.spec.remember = {{"game.ini", "launcher", "game", false, false},
                         {"choice.ini", "launcher", "game", true, false},
                         {"wide.ini", "launcher", "game", false, true}};
    re::write_file(rig.in_dir("game.ini"), std::string("; mine\r\n[launcher]\r\ngame = old\r\nvolume = 7\r\n"));
    re::write_file(rig.in_dir("choice.ini"), std::string("[launcher]\r\ngame = chosen\r\n"));
    check(rig.install(), "installs: " + rig.error);
    const auto game = [&](const std::string& file) {
        re::IniFile ini;
        ini.load(rig.in_dir(file));
        return ini.get("launcher", "game").value_or("(none)");
    };
    same(content(rig.in_dir("game.ini")), "; mine\r\n[launcher]\r\ngame = " + rig.choice.game + "\r\nvolume = 7\r\n",
         "only the one line changes");
    same(game("choice.ini"), "chosen", "the choice of the player stays");
    wchar_t text[1024] = {};
    GetPrivateProfileStringW(L"launcher", L"game", L"", text, 1024, widen(rig.in_dir("wide.ini")).c_str());
    same(narrow(text), rig.choice.game, "a program with the profile functions reads it");
    re::remove_file(rig.in_dir("choice.ini"));
    check(rig.install(), "installs again: " + rig.error);
    same(game("choice.ini"), rig.choice.game, "written if there is none");
    {
        const std::string before = content(rig.in_dir("game.ini"));
        const HANDLE locked =
            CreateFileW(widen(rig.in_dir("game.ini")).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        check(!rig.install() && rig.error.find("game.ini") != std::string::npos, "unreadable: " + rig.error);
        CloseHandle(locked);
        same(content(rig.in_dir("game.ini")), before, "is not written over");
    }
}

namespace {

// Every file below the folder with its content, to compare the state before and after.
std::string tree(const std::string& dir) {
    std::string out;
    for (const std::string& name : re::list_dir(dir, false))
        out += dir + "/" + name + "=" + content(join_path(dir, name)) + "\n";
    for (const std::string& name : re::list_dir(dir, true)) out += name + "/\n" + tree(join_path(dir, name));
    return out;
}

std::string entry(const Rig& rig) {
    std::string out;
    for (const char* name : {"DisplayVersion", "InstallLocation", "RigDir", "QuietUninstallString"})
        out += rig.value(name) + "\n";
    return out;
}

}  // namespace

RE_TEST(setup_long_step_goes_back) {
    Rig rig;
    rig.spec.long_step = true;
    rig.choice.desktop = true;
    rig.spec.remember = {{"rig.ini", "launcher", "game", false, false}};
    // The settings of an installation that was removed long ago.
    re::write_file(rig.in_dir("rig.ini"), std::string("[launcher]\r\nvolume = 7\r\n"));
    const std::string before = tree(rig.root);
    const auto good = rig.spec.after_install;
    bool cancel = false;
    const auto install = [&] {
        rig.error.clear();
        const std::string bytes = "program " + rig.payload;
        const Progress progress{{}, [&] { return cancel; }};
        return re::setup::install(
            rig.spec, rig.places, rig.choice, [&](int) { return Blob{bytes.data(), bytes.size()}; }, &rig.error,
            progress);
    };
    rig.spec.after_install = [&](const Places& places, const Choice&, const Progress&, std::string* error) {
        re::write_file(join_path(places.install_dir, "rig.log"), std::string("log"));
        check(file_exists(rig.in_dir("rig.exe")) && file_exists(rig.desktop_link()), "the hook runs after all else");
        *error = "from the hook";
        ++rig.hooks;
        return false;
    };
    check(!install(), "the hook fails");
    same(rig.error, "from the hook", "its text");
    check(rig.hooks == 0, "after_uninstall took back what the hook did");
    same(tree(rig.root), before, "the folders are as before, the settings too");
    check(!key_exists(rig.places.apps_key), "no Apps entry");

    rig.spec.after_install = good;
    check(install(), "installs: " + rig.error);
    const std::string installed = tree(rig.root), registered = entry(rig);
    rig.payload = "2";
    rig.spec.version = "2.0.0";
    rig.spec.after_install = [&](const Places&, const Choice&, const Progress&, std::string*) {
        check(rig.value("DisplayVersion") == "2.0.0", "the update is there");
        cancel = true;
        return true;
    };
    check(!install(), "an update that is cancelled, by a hook that does not look");
    check(rig.error.find("cancelled") != std::string::npos, "says so: " + rig.error);
    check(tree(rig.root) == installed, "the former version is back, with its links");
    same(entry(rig), registered, "in the Apps entry too");
    check(rig.hooks == 1, "and keeps what its hook made");
    rig.spec.after_install = good;
    check(!install() && tree(rig.root) == installed && rig.hooks == 1, "cancelled before the hook: it does not run");
    cancel = false;
    check(install() && rig.value("DisplayVersion") == "2.0.0", "then the update works: " + rig.error);
}

RE_TEST(setup_refuse_target) {
    Rig rig;
    rig.spec.refuse_target = [&](const std::string& target, std::string* reason) {
        same(target, rig.places.install_dir, "the folder");
        *reason = "not here";
        return true;
    };
    check(!rig.install(), "refused");
    same(rig.error, "not here", "the reason");
    check(!re::dir_exists(rig.places.install_dir), "nothing was made");
}

// The command of the Apps entry, as Windows starts it: the installed copy removes itself. Characters that mean
// something to cmd are in the folder.
RE_TEST(setup_own_copy_goes) {
    const std::string root = join_path(join_path(re::executable_dir(), "setup t\xc3\xb6st"),
                                       "a & b %i ^ (1)! " + std::to_string(re::high_res_counter()));
    re::launcher::Run run;
    run.exe = ANVIL_TEST_SETUP;
    run.args = {"/testroot", root};
    run.capture = true;
    run.timeout_ms = 60000;
    const re::launcher::RunResult installed = re::launcher::run(run);
    check(installed.exit_code == 0, "installs: " + installed.error + installed.output);

    Spec spec;
    spec.name = "anvil-own-copy";
    const Places places = places_for(spec, "", root);
    run.args = re::launcher::split_command_line(detail::registry_text(places.apps_key, "QuietUninstallString"));
    check(run.args.size() == 5, "a program and four arguments");
    if (run.args.empty()) return;
    run.exe = run.args.front();
    run.args.erase(run.args.begin());
    run.dir = places.install_dir;  // the worst place to start from
    const re::launcher::RunResult removed = re::launcher::run(run);
    check(removed.exit_code == 0, "uninstalls: " + removed.error + removed.output);
    const double start = re::now_seconds();
    while (re::dir_exists(places.install_dir) && re::now_seconds() - start < 30) re::sleep_ms(50);
    check(!re::dir_exists(places.install_dir), "the copy and the folder are gone");
    check(!key_exists(places.apps_key), "the key too");
    check(re::remove_dir(root), "nothing else was in the test root");
    re::remove_dir(re::parent_dir(root));
}

namespace {

// ferry-setup.exe (samples/setup) with a fresh test root and a ROM.
struct Ferry {
    std::string base =
        join_path(join_path(re::executable_dir(), "setup f\xc3\xa4hre"), std::to_string(re::high_res_counter()));
    std::string root = join_path(base, "root"), rom = join_path(base, "my game.rom");
    std::string log = join_path(re::launcher::env_value("TEMP"), "ferry-setup.log");
    Places places;

    Ferry() {
        Spec spec;
        spec.name = "ferry";
        spec.menu_folder = "Tin Ferry";
        places = places_for(spec, "", root);
        re::write_file(rom, "TIN FERRY " + std::string(1000, '.') + " THE END");
    }
    ~Ferry() {
        run({"/S", "/uninstall"});
        for (const std::string& dir : {places.install_dir, root, base}) {
            for (const std::string& name : re::list_dir(dir, false)) re::remove_file(join_path(dir, name));
            re::remove_dir(dir);
        }
        re::remove_dir(re::parent_dir(base));
    }
    Ferry(const Ferry&) = delete;
    Ferry& operator=(const Ferry&) = delete;

    re::launcher::Run command(std::vector<std::string> args) const {
        args.insert(args.end(), {"/testroot", root});
        re::launcher::Run run;
        run.exe = ANVIL_TEST_FERRY_SETUP;
        run.args = std::move(args);
        run.wait = true;
        run.timeout_ms = 60000;
        return run;
    }
    int run(const std::vector<std::string>& args) const { return re::launcher::run(command(args)).exit_code; }
    // What this run adds to the log.
    std::string log_of(const std::vector<std::string>& args, int wanted, const std::string& what) const {
        const size_t old = static_cast<size_t>(re::file_size(log));
        const int code = run(args);
        check(code == wanted, what + ": " + std::to_string(code) + ", wanted " + std::to_string(wanted));
        const std::string all = content(log);
        return all.size() > old ? all.substr(old) : "";
    }
    std::string in_dir(const std::string& name) const { return join_path(places.install_dir, name); }
    bool nothing_left() const { return !re::dir_exists(root) && !key_exists(places.apps_key); }
};

}  // namespace

RE_TEST(setup_ferry_silent) {
    const Ferry ferry;
    check(ferry.run({"/S"}) == 3, "without /rom: 3");
    check(ferry.run({"/S", "/rom", ferry.base}) == 3, "a folder is no ROM: 3");
    std::string log = ferry.log_of({"/S", "/rom", ferry.rom, "/lang", "klingon"}, 1, "an unknown language");
    check(log.find("klingon") != std::string::npos && ferry.nothing_left(), "the log names it: " + log);

    log = ferry.log_of({"/S", "/rom", ferry.rom, "/lang", "GERMAN"}, 0, "installs");
    check(log.find("Copying the game 10 %") != std::string::npos &&
              log.find("Copying the game 100 %") != std::string::npos,
          "all ten steps are in the log: " + log);
    same(content(ferry.in_dir("ferry.rom")), content(ferry.rom), "the copy of the game");
    same(content(ferry.in_dir("language.txt")), "german", "the option of the command line");
    same(detail::registry_text(ferry.places.apps_key, "RomPath"), ferry.rom, "the file in the Apps entry");
    check(ferry.run({"/S", "/rom", ferry.rom}) == 0, "again without the option");
    same(content(ferry.in_dir("language.txt")), "english", "the fallback");
    check(ferry.run({"/S", "/uninstall"}) == 0, "uninstalls");
    check(!re::dir_exists(ferry.places.install_dir) && !key_exists(ferry.places.apps_key), "nothing is left");
}

RE_TEST(setup_ferry_fails) {
    const Ferry ferry;
    const std::string damaged = join_path(ferry.base, "damaged.rom");
    re::write_file(damaged, std::string("TIN FERRY ..."));
    std::string log = ferry.log_of({"/S", "/rom", damaged, "/desktop"}, 1, "the long step fails");
    check(log.find("its end is missing") != std::string::npos, "the log says why: " + log);
    check(ferry.nothing_left(), "no file and no registry value is left");

    re::write_file(ferry.in_dir("tinferry.exe"), std::string("original"));
    log = ferry.log_of({"/S", "/rom", ferry.rom}, 1, "a folder the game refuses");
    check(log.find("holds the original") != std::string::npos, "the reason is in the log: " + log);
    check(re::list_dir(ferry.places.install_dir, false).size() == 1 && !key_exists(ferry.places.apps_key),
          "nothing was installed");
}

RE_TEST(setup_ferry_window) {
    using namespace re::test_setup;
    const Ferry ferry;
    re::launcher::Run start = ferry.command({"-background", "/rom", ferry.rom, "/lang", "german", "/pause", "300"});
    start.wait = false;
    start.timeout_ms = 0;
    start.watch = true;
    const re::launcher::RunResult program = re::launcher::run(start);
    const HWND window = setup_window(ferry.places.install_dir);
    check(window != nullptr, "the window");
    if (!window) return;
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    const HWND bar = GetDlgItem(window, IDC_PROGRESS), language = GetDlgItem(window, IDC_OPTION);
    const auto visible = [](HWND control) { return (GetWindowLongW(control, GWL_STYLE) & WS_VISIBLE) != 0; };
    const auto position = [&] { return SendMessageW(bar, PBM_GETPOS, 0, 0); };
    check(bar && !visible(bar), "no bar yet");
    check(SendMessageW(language, CB_GETCURSEL, 0, 0) == 1, "the language of the command line is chosen");

    PostMessageW(window, WM_COMMAND, IDOK, 0);
    check(wait_for(20, [&] { return position() >= 20; }), "the bar moves");
    check(visible(bar) && !enabled(window, IDOK) && !IsWindowEnabled(language), "only Cancel is left");
    same(item_text(window, IDCANCEL), "&Cancel", "button");
    same(item_text(window, IDC_STATUS), "Copying the game", "what it does");
    check(file_exists(ferry.in_dir("ferry-engine.exe")), "the programs are there already");
    SendMessageW(window, WM_COMMAND, IDCANCEL, 0);
    check(wait_for(20, [&] { return enabled(window, IDOK); }), "the window is ready again");
    check(!visible(bar) && ferry.nothing_left(), "everything is gone");
    same(item_text(window, IDCANCEL), "&Close", "button");
    check(!enabled(window, IDC_UNINSTALL), "nothing to uninstall");

    SendMessageW(language, CB_SETCURSEL, 0, 0);
    SendMessageW(window, WM_COMMAND, IDOK, 0);
    same(item_text(window, IDOK), "&Update", "installs at the second try");
    same(content(ferry.in_dir("language.txt")), "english", "in the language of the list");
    PostMessageW(window, WM_COMMAND, IDCANCEL, 0);
    const bool closed = wait_for(30, [&] { return program.ended().has_value(); });
    check(closed, "the window closes");
    if (!closed) end_process(process);
    check(program.ended().value_or(-1) == 0, "exit code 0");
}
#endif
