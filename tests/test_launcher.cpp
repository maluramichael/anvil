// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Launcher core: command line, ini, model, zip, mods, processes, and a small game that hooks into all of it.
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include <chrono>
#include <string>
#include <vector>

#include "lantern.h"
#include "re/clock.h"
#include "re/launcher/command.h"
#include "re/launcher/launcher.h"
#include "re/launcher/zip.h"
#include "re/test.h"

using re::test::check;
using namespace re::launcher;

namespace {

using Strings = std::vector<std::string>;

void same(const std::string& got, const std::string& want, const std::string& what) {
    check(got == want, what + " (\"" + got + "\", wanted \"" + want + "\")");
}

void same(const Strings& got, const Strings& want, const std::string& what) {
    same(join_command_line(got), join_command_line(want), what);
}

// A fresh folder below the test program, also with a space and an umlaut in the name.
std::string fresh(const std::string& name) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::string dir = join_path(join_path(executable_dir(), "launcher test ö"), name + std::to_string(stamp));
    make_dirs(dir);
    return dir;
}

std::string read(const std::string& path) {
    std::string out;
    read_file(path, &out);
    return out;
}

void write(const std::string& path, const std::string& data) {
    check(write_file(path, data), "write " + path);
}

void put(std::string& out, uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out += static_cast<char>((value >> (8 * i)) & 0xFF);
}

struct Item {
    std::string name, data, packed;  // packed empty: stored
    uint32_t crc = 0;
};

std::string make_zip(const std::vector<Item>& items) {
    std::string out, dir;
    for (const Item& item : items) {
        const std::string& body = item.packed.empty() ? item.data : item.packed;
        const uint32_t method = item.packed.empty() ? 0 : 8;
        const uint32_t crc = item.crc ? item.crc : crc32(item.data);
        const uint32_t at = static_cast<uint32_t>(out.size());
        put(out, 0x04034b50, 4);
        put(out, 20, 2);
        put(out, 0x800, 2);
        put(out, method, 2);
        put(out, 0, 4);
        put(out, crc, 4);
        put(out, static_cast<uint32_t>(body.size()), 4);
        put(out, static_cast<uint32_t>(item.data.size()), 4);
        put(out, static_cast<uint32_t>(item.name.size()), 2);
        put(out, 0, 2);
        out += item.name + body;
        put(dir, 0x02014b50, 4);
        put(dir, 20, 2);
        put(dir, 20, 2);
        put(dir, 0x800, 2);
        put(dir, method, 2);
        put(dir, 0, 4);
        put(dir, crc, 4);
        put(dir, static_cast<uint32_t>(body.size()), 4);
        put(dir, static_cast<uint32_t>(item.data.size()), 4);
        put(dir, static_cast<uint32_t>(item.name.size()), 2);
        dir.append(12, '\0');
        put(dir, at, 4);
        dir += item.name;
    }
    const uint32_t at = static_cast<uint32_t>(out.size());
    out += dir;
    put(out, 0x06054b50, 4);
    put(out, 0, 4);
    put(out, static_cast<uint32_t>(items.size()), 2);
    put(out, static_cast<uint32_t>(items.size()), 2);
    put(out, static_cast<uint32_t>(dir.size()), 4);
    put(out, at, 4);
    put(out, 0, 2);
    return out;
}

std::string quick_brown() {
    std::string text;
    for (int i = 0; i < 12; ++i)
        text += "line " + std::to_string(i) + ": the quick brown fox jumps over the lazy dog, " +
                std::to_string(i * 7 % 13) + " times\n";
    return text;
}

// zlib, level 9, raw deflate of quick_brown() (dynamic Huffman block).
const char kDynamic[] =
    "\x95\xd2\x49\x0e\x83\x30\x14\x03\xd0\x7d\x4f\xe1\x03\x74\x41\x80\x34\xc0\x6d\x3a\x84\x12\x08\x84\x32\x74\x3a\x3d"
    "\x6a\x25\xa4\x9f\xa5\xd7\x5f\x4f\x5f\xb2\xed\xdd\x60\x91\x54\x58\x1a\x8b\xc7\xea\xae\x1d\x2e\x53\x78\x0d\xa8\xc3"
    "\x1b\xed\xda\x8f\x33\xc2\xd3\x4e\xff\xb3\x3f\x7f\x3f\xb8\x85\xfb\x11\x09\x16\xd7\xdb\xf9\xe0\x7f\x58\x91\xd8\x48"
    "\x9c\x92\x58\x49\x9c\x91\xb8\x90\x38\x27\x71\x2a\xb1\x26\x71\x29\xf1\x89\xc4\x99\xc4\x86\x0d\x2c\xea\xaa\x20\x75"
    "\x2e\x71\xc9\xbe\x8e\xca\x52\xec\xc8\x74\xa4\xd9\x95\xa9\xbd\xaf\x0d";
// The same for "abcabcabcabc hello" (fixed Huffman block).
const char kFixed[] = "\x4b\x4c\x4a\x4e\x84\x21\x85\x8c\xd4\x9c\x9c\x7c\x00";

struct FakeView : View {
    std::vector<std::string> messages;
    std::string shown, shot;
    int asked = 0, answer = 0, refreshed = 0;
    bool closed = false;

    void refresh() override { ++refreshed; }
    void show(const std::string& page, const std::string& control) override { shown = page + "/" + control; }
    void message(Severity, const std::string& text) override { messages.push_back(text); }
    int ask(const std::string&, const std::vector<std::string>&, int) override {
        ++asked;
        return answer;
    }
    std::string pick(PathKind, const std::string&, const std::string&, const std::string&) override { return {}; }
    bool screenshot(const std::string& file) override {
        shot = file;
        return true;
    }
    void close() override { closed = true; }
};

void declare_controls(Model& m) {
    m.add_page("game", "Game");
    m.add_page("video", "Video");
    m.add_page("debug", "Developer", true);
    m.add("", Kind::Path, "game_dir", "Game folder").stored("game", "paths", "game").as_switch("-data");
    m.add("video", Kind::Choice, "renderer", "Renderer")
        .with_choices({{"auto", "Automatic", ""}, {"d3d9", "Direct3D 9", "dx9"}})
        .with_default("auto")
        .stored("game", "display", "renderer")
        .as_switch("-renderer");
    m.add("video", Kind::Check, "fullscreen", "Fullscreen")
        .with_default("1")
        .stored("game", "display", "fullscreen")
        .as_flag({"-fullscreen"}, {"-window"});
    Control& size = m.add("video", Kind::Choice, "resolution", "Resolution").with_default("0x0");
    size.editable = true;
    size.stored_size("game", "display", "width", "height");
    m.add("game", Kind::Choice, "speed", "Speed")
        .with_choices({{"1x", "1x", ""}, {"2x", "2x", "2"}})
        .with_default("1x")
        .as_switch("-speed");
    m.find("speed")->arg.none = "1x";
    m.add("game", Kind::Slider, "volume", "Volume").with_range(0, 100).with_default("80").stored("game", "", "volume");
    m.add("game", Kind::Check, "traffic", "Traffic")
        .with_default("1")
        .stored("game", "game", "traffic")
        .as_flag({"-traffic", "1"}, {"-traffic", "0"});
    m.add("game", Kind::Keys, "jump", "Jump").with_default("Space").stored("game", "keys", "jump");
    m.add("game", Kind::Keys, "fire", "Fire").with_default("Ctrl").stored("game", "keys", "fire");
    m.add("debug", Kind::Text, "levels", "Levels").as_switch("-level", Form::Each);
    m.add("debug", Kind::Text, "list", "List file").as_switch("");
    m.find("list")->arg.prefix = "@";
    m.add("debug", Kind::Text, "more", "More switches").as_switch("", Form::Raw);
}

struct TestGame : Launcher {
    TestGame(const Info& info, View& view) : Launcher(info, view) {}

    std::string mods_dir;
    std::string candidate;
    std::vector<Run> runs;
    int changes = 0, presses = 0;
    bool hooked_switch = false;
    std::function<std::optional<int>()> game_ended;
    std::string config;  // set by the game switch -config, decides where the ini is

    void declare() override {
        add_ini({"game", "game.ini"});
        declare_controls(model);
        model.add("game", Kind::List, "mods", "Mods");
        model.add("game", Kind::Button, "intro", "Play intro");
        use_mods(mods_dir);
    }
    std::vector<std::string> folder_candidates() override { return {join_path(dir(), "nowhere"), candidate}; }
    FolderState check_folder(const std::string& folder) override {
        if (!missing_file(folder, {"Data/Main.pak"}).empty()) return {false, Severity::Error, "files missing"};
        return Launcher::check_folder(folder);
    }
    void changed(const std::string&) override { ++changes; }
    void pressed(const std::string& id, Progress& progress) override {
        if (id == "intro") ++presses;
        progress.report(1, "done");
    }
    RunResult run_engine(const Run& r) override {
        runs.push_back(r);
        RunResult result;
        result.started = true;
        result.exit_code = 7;
        if (r.watch) result.ended = game_ended;
        return result;
    }
    std::string ini_path(const IniSpec& spec) const override {
        return config.empty() ? Launcher::ini_path(spec) : join_path(config, spec.file);
    }
    bool launcher_switch(const std::string& name, const std::function<std::string()>& next) override {
        if (name == "-config") {
            config = next();
            return true;
        }
        if (name != "-mine") return false;
        hooked_switch = next() == "yes";
        return true;
    }
};

Info test_info() {
    Info info;
    info.id = "anvil-launcher-test";
    info.title = "Test Game";
    info.env_prefix = "ANVILTEST_GAME";
    info.engines = {"game"};
    return info;
}

// Launcher folder with engine, game folder and settings.
struct Setup {
    std::string dir, game, ini;
    Setup() {
        dir = fresh("launcher");
        game = fresh("game");
        ini = join_path(dir, "game.ini");
#ifdef _WIN32
        write(join_path(dir, "game.exe"), "");
#else
        write(join_path(dir, "game"), "");
#endif
        write(join_path(game, "data/main.pak"), "x");
    }
};

}  // namespace

RE_TEST(launcher_command_line) {
    const Strings args = {"plain", "with space", "", "quote\"d", "back\\slash", "C:\\dir with space\\", "a\\\"b", "ö"};
    const std::string line = join_command_line(args);
    same(split_command_line(line), args, "join and split round trip");
#ifdef _WIN32
    int n = 0;
    const std::string ascii = join_command_line({"plain", "with space", "", "quote\"d", "C:\\dir with space\\"});
    wchar_t** w = CommandLineToArgvW((L"x " + std::wstring(ascii.begin(), ascii.end())).c_str(), &n);
    check(w && n == 6, "Windows splits the line into the same number of arguments");
    if (w && n == 6) {
        check(std::wstring(w[3]).empty(), "the empty argument survives");
        check(std::wstring(w[4]) == L"quote\"d", "the quote survives");
        check(std::wstring(w[5]) == L"C:\\dir with space\\", "trailing backslash survives");
    }
    if (w) LocalFree(w);
#endif
}

RE_TEST(launcher_ini_keeps_foreign_lines) {
    const std::string before =
        "\xEF\xBB\xBF; my comment\r\nloose=1\r\n[Display]\r\n  Renderer = auto   \r\nunknown=keep me\r\n\r\n"
        "[other]\r\n# note\r\nx = \"  padded \"\r\n";
    IniFile ini;
    ini.parse(before);
    same(ini.text(), before, "unchanged text stays byte for byte");
    same(ini.get("display", "renderer").value_or("?"), "auto", "case and spaces do not matter");
    same(ini.get("", "loose").value_or("?"), "1", "a line before the first section");
    same(ini.get("other", "x").value_or("?"), "  padded ", "quotes keep outer spaces");
    check(!ini.get("display", "x"), "a key of another section is not found");
    ini.set("display", "renderer", "d3d9\n[evil]");
    ini.set("Display", "width", "800");
    ini.set("new", "a", "b");
    ini.set("", "top", "2");
    same(ini.text(),
         "\xEF\xBB\xBF; my comment\r\nloose=1\r\ntop=2\r\n[Display]\r\n  Renderer = d3d9[evil]\r\nunknown=keep me\r\n"
         "width=800\r\n\r\n[other]\r\n# note\r\nx = \"  padded \"\r\n\r\n[new]\r\na=b\r\n",
         "only the changed and new lines differ");
}

RE_TEST(launcher_ini_keeps_utf16) {
    // What WritePrivateProfileStringW writes: "[a]\r\nx=Müller 𝄞\r\n" in UTF-16 LE with its mark.
    const char16_t text[] = u"\uFEFF[a]\r\nx=M\u00FCller \U0001D11E\r\n";
    std::string file;
    for (const char16_t c : text)
        if (c) file += {static_cast<char>(c & 0xFF), static_cast<char>(c >> 8)};
    IniFile ini(true);  // the mark wins over the code page
    ini.parse(file);
    same(ini.text(), file, "unchanged text stays byte for byte");
    same(ini.get("a", "x").value_or("?"), "M\xC3\xBCller \xF0\x9D\x84\x9E", "the value comes as UTF-8");
    check(ini.set("a", "y", "\xC3\xA4"), "set");
    IniFile again;
    again.parse(ini.text());
    check(ini.text().compare(0, 2, "\xFF\xFE") == 0, "still UTF-16");
    same(again.get("a", "y").value_or("?"), "\xC3\xA4", "the new line is UTF-16 too");
}

RE_TEST(launcher_model) {
    Model m;
    declare_controls(m);
    check(m.validate(false).empty(), "the defaults are valid");
    check(!m.dirty(), "nothing changed yet");
    same(m.arguments(), {"-renderer", "auto", "-fullscreen", "-traffic", "1"}, "default arguments");

    m.set("game_dir", "C:\\My Games\\x");
    m.set("renderer", "D3D9");
    m.set("fullscreen", "0");
    m.set("speed", "2x");
    m.set("traffic", "0");
    m.set("levels", " m01  m02;m03 ");
    m.set("list", "films.txt");
    m.set("more", "-x \"a b\"");
    same(m.arguments(),
         {"-data", "C:\\My Games\\x", "-renderer", "dx9", "-window", "-speed", "2", "-traffic", "0", "-level", "m01",
          "-level", "m02", "-level", "m03", "@films.txt", "-x", "a b"},
         "every switch form");
    check(m.dirty(), "a stored value changed");

    m.find("renderer")->disabled_when([](const Model& model) {
        return model.checked("fullscreen") ? std::string() : std::string("needs fullscreen");
    });
    check(join_command_line(m.arguments()).find("-renderer") == std::string::npos, "a disabled control is not passed");
    m.find("speed")->passed_when([](const Model&) { return false; });
    check(join_command_line(m.arguments()).find("-speed") == std::string::npos, "passed_when leaves a switch off");

    m.set("volume", "101");
    m.set("resolution", "100x100");
    check(m.validate(true).size() == 2, "range and size are checked");
    m.set("volume", "nan");
    check(m.problem(*m.find("volume")).find("not a number") != std::string::npos, "nan is not a number");
    m.set("volume", "55,5");
    m.set("resolution", "1920 x 1080");
    check(m.validate(false).empty(), "comma and spaces are accepted");
    m.set("renderer", "glide");
    m.set("fullscreen", "1");
    check(m.validate(false).size() == 1, "a value that is no choice and was not loaded");

    check(m.key_conflicts().empty(), "no key conflicts yet");
    m.set("fire", "Alt, SPACE");
    const auto conflicts = m.key_conflicts();
    check(conflicts.size() == 1 && conflicts[0].first == "jump" && conflicts[0].second == "fire", "double binding");
    m.find("fire")->key_set = "player 2";
    check(m.key_conflicts().empty(), "the same key in another key set is no conflict");
    m.find("fire")->max_keys = 1;
    check(!m.problem(*m.find("fire")).empty(), "too many keys");

    m.reset("video");
    check(m.value("renderer") == "auto" && m.value("speed") == "2x", "reset one page");
    m.reset();
    check(m.value("volume") == "80" && m.value("game_dir") == "C:\\My Games\\x", "reset all but the game folder");

    same(m.uncovered_switches({"-renderer", "-window", "-nothing"}), {"-nothing"}, "switch coverage");
    same(m.uncovered_keys("game", {{"display", "width"}, {"keys", "use"}}), {"keys.use"}, "ini key coverage");

    Model other;
    declare_controls(other);
    other.add("video", Kind::Check, "renderer", "Replaced");
    check(other.find("renderer")->kind == Kind::Check, "add replaces a control");
    other.remove("renderer");
    check(!other.find("renderer"), "remove drops a control");
}

RE_TEST(launcher_captured_keys_survive_save_and_restart) {
    const Setup s;
    write(s.ini, "[keys]\njump=Space\nfire=Space\n");
    FakeView view;
    TestGame game(test_info(), view);
    const Strings args{"-background", "-ini", s.ini, "-data", s.game};
    game.start(s.dir, args);
    check(game.model.key_conflicts().size() == 1, "old duplicate bindings still load and warn");

    game.model.find("jump")->key_set = "player 2";
    game.set("fire", "Ctrl");
    game.bind_key("fire", 0, "Space");
    same(game.model.value("jump"), "Space", "a different key set keeps its key");
    game.model.find("jump")->key_set.clear();
    game.model.exclusive_keys = false;
    game.set("fire", "Ctrl");
    game.bind_key("fire", 0, "Space");
    same(game.model.value("jump"), "Space", "games can opt out of moving keys");
    game.model.exclusive_keys = true;
    const auto result = game.bind_key("fire", 0, "Space");
    same(result.changed, {"jump"}, "only the displaced action changed");
    check(game.save(), "save the new binding");
    IniFile stored;
    check(stored.load(s.ini) && stored.get("keys", "jump") == "none", "save explicitly unbound");

    TestGame restarted(test_info(), view);
    restarted.start(s.dir, args);
    same(restarted.model.value("jump"), "none", "an unbound action survives a new launcher");
    same(restarted.model.value("fire"), "Space", "the new owner survives a new launcher");
    check(restarted.model.key_conflicts().empty(), "the old conflict was resolved");
    set_env("ANVILTEST_GAME_BACKGROUND", "");
}

RE_TEST(launcher_folders) {
    const std::string dir = fresh("folders");
    write(join_path(dir, "DATA/Sub/File.BIN"), "1");
    write(join_path(dir, "empty.dat"), "");
    check(!find_nocase(dir, "data/sub/file.bin").empty(), "case does not matter");
    same(missing_file(dir, {"data/sub/file.bin", "empty.dat"}), "empty.dat", "an empty file counts as missing");
    same(parse_steam_libraries("\"libraryfolders\" { \"0\" { \"path\"\t\t\"D:\\\\Games\\\\Steam\" } }"),
         {"D:\\Games\\Steam"}, "Steam library file");
    check(!write_file(join_path(dir, "empty.dat/below"), "x"), "a file is no folder");
}

RE_TEST(launcher_zip) {
    std::string out;
    check(inflate_raw(reinterpret_cast<const uint8_t*>(kDynamic), sizeof(kDynamic) - 1, quick_brown().size(), &out) &&
              out == quick_brown(),
          "dynamic block");
    check(inflate_raw(reinterpret_cast<const uint8_t*>(kFixed), sizeof(kFixed) - 1, 18, &out) &&
              out == "abcabcabcabc hello",
          "fixed block");
    check(!inflate_raw(reinterpret_cast<const uint8_t*>(kDynamic), 20, quick_brown().size(), &out), "cut input fails");
    check(!inflate_raw(reinterpret_cast<const uint8_t*>(kDynamic), sizeof(kDynamic) - 1, 100, &out), "too much output");
    check(crc32("123456789") == 0xCBF43926u, "CRC-32 check value");

    std::string clean;
    check(safe_zip_path("a/./b//c.txt", &clean) && clean == "a/b/c.txt", "cleaned path");
    for (const char* bad :
         {"/a", "\\a", "../a", "a/../../b", "C:/a", "a/con.txt", "a/LPT1", "a./b", "a /b", "a\x01", "a|b", "", "./"})
        check(!safe_zip_path(bad, &clean), std::string("rejected: ") + bad);
}

RE_TEST(launcher_mods) {
    const std::string dir = fresh("mods");
    write(join_path(dir, "Alpha/mod.ini"), "name = Alpha Mod\nversion = 1.0\nmin_engine = 2.0\n");
    write(join_path(dir, "Alpha/data/a.txt"), "a");
    write(join_path(dir, "beta/data/A.txt"), "b");
    write(join_path(dir, "gamma/readme"), "c");
    make_dirs(join_path(dir, ".hidden"));
    write(join_path(dir, "load_order.txt"), "# a comment\n beta \n# gamma\n# not a folder\ngone\n");

    Mods mods;
    mods.engine_version = "1.5";
    mods.scan(dir);
    Strings got;
    for (const Mod& m : mods.list()) got.push_back((m.enabled ? "+" : "-") + m.folder);
    same(got, {"+beta", "-gamma", "+gone", "-Alpha"}, "order, ticks, comments and new folders");
    check(!mods.list()[2].exists && !mods.list()[2].problem.empty(), "a missing mod is named");
    same(mods.list()[3].info.name, "Alpha Mod", "name from mod.ini");
    check(mods.list()[3].problem.find("2.0") != std::string::npos, "needs a newer engine");
    check(!mods.dirty(), "clean after scan");

    mods.enable(3, true);
    check(mods.move(3, -3) == 0 && mods.dirty(), "move to the top");
    mods.scan(dir);
    check(mods.list()[0].folder == "Alpha" && mods.list()[0].enabled, "a rescan keeps unsaved changes");
    const auto conflicts = mods.file_conflicts();
    check(conflicts.size() == 1 && conflicts[0].winner == "Alpha Mod" && conflicts[0].loser == "beta", "same file");
    check(mods.save("Test Game") && !mods.dirty(), "save");
    check(read(join_path(dir, "load_order.txt")).find("\nAlpha\nbeta\n# gamma\ngone\n") != std::string::npos,
          "file format");

    const std::string zips = fresh("zips");
    const std::string good = join_path(zips, "new mod.zip");
    write(good, make_zip({{"mod.ini", "name=N\n", "", 0},
                          {"data/big.txt", quick_brown(), std::string(kDynamic, sizeof(kDynamic) - 1), 0}}));
    InstallResult result = mods.install(good, false);
    check(result.ok && result.files == 2, "install " + result.error);
    same(result.folder, "new mod", "folder named after the archive");
    same(read(join_path(dir, "new mod/data/big.txt")), quick_brown(), "unpacked content");
    check(mods.index_of("new mod") == 4 && mods.list()[4].enabled, "enabled behind the last enabled mod");
    result = mods.install(good, false);
    check(!result.ok && result.exists, "an existing folder needs a yes");
    check(mods.install(good, true).ok, "overwrite");

    struct Stop : Progress {
        double last = 0;
        bool stop = false;
        void report(double fraction, const std::string&) override { last = fraction; }
        bool cancelled() override { return stop; }
    } progress;
    check(mods.install(good, true, &progress).ok && progress.last == 1, "install reports up to 1");
    progress.stop = true;
    const std::string cancelled = join_path(zips, "cancelled.zip");
    write(cancelled, make_zip({{"a.txt", "1", "", 0}}));
    check(!mods.install(cancelled, false, &progress).ok && !dir_exists(join_path(dir, "cancelled")),
          "a cancelled install writes nothing");

    const std::string bad = join_path(zips, "bad.zip");
    write(bad, make_zip({{"ok.txt", "1", "", 0}, {"../out.txt", "2", "", 0}}));
    check(!mods.install(bad, false).ok && !dir_exists(join_path(dir, "bad")), "one unsafe name rejects everything");
    write(bad, make_zip({{"top/ok.txt", "1", "", 0}, {"top/broken.txt", "2", "", 123}}));
    check(!mods.install(bad, false).ok && !dir_exists(join_path(dir, "top")), "a CRC error writes nothing");
    write(bad, "no zip");
    check(!mods.install(bad, false).ok, "not a zip");
}

RE_TEST(launcher_processes) {
    Run r;
#ifdef _WIN32
    r.exe = env_value("ComSpec");
    r.args = {"/c", "echo hello& exit 7"};
#else
    r.exe = "/bin/sh";
    r.args = {"-c", "echo hello; exit 7"};
#endif
    r.capture = true;
    r.timeout_ms = 20000;
    RunResult result = run(r);
    check(result.started && result.exit_code == 7, "exit code " + std::to_string(result.exit_code) + result.error);
    check(result.output.find("hello") != std::string::npos, "captured output");

#ifdef _WIN32
    r.exe = env_value("SystemRoot") + "\\System32\\ping.exe";
    r.args = {"-n", "20", "127.0.0.1"};
#else
    r.exe = "/bin/sleep";
    r.args = {"20"};
#endif
    r.timeout_ms = 300;
    result = run(r);
    check(result.started && result.timed_out, "a hanging program is ended");

    r.exe = join_path(fresh("run"), "missing.exe");
    r.args.clear();
    result = run(r);
    check(!result.started && !result.error.empty(), "a missing program is reported");
}

RE_TEST(launcher_hooks) {
    const Setup s;
    write(s.ini, "; mine\nvolume=30\n[display]\nrenderer=glide\nwidth=800\nheight=600\nfuture=1\n");
    FakeView view;
    TestGame game(test_info(), view);
    game.candidate = s.game;
    game.mods_dir = "mods";
    game.start(s.dir, {"-window", "-speed", "2", "-traffic", "0", "-mine", "yes"});

    check(!game.run_switches(), "no test switch: the window opens");
    same(game.folder(), s.game, "folder found through the candidates hook");
    same(game.model.value("renderer"), "glide", "a value the launcher does not know stays");
    same(game.model.value("resolution"), "800x600", "two keys, one control");
    same(game.model.value("volume"), "30", "value without section");
    check(!game.model.checked("fullscreen") && game.model.value("speed") == "2x" && !game.model.checked("traffic"),
          "switches preset the controls");
    check(game.hooked_switch, "a switch of the game goes to its hook");
    check(game.status().severity == Severity::Ok, "ready: " + game.status().text);
    // Two players have the same labels: a double binding names the group.
    for (const char* id : {"one", "two"})
        game.model.add("keys", Kind::Keys, id, "Jump").in_group(std::string("Player ") + id).with_default("E");
    const std::string twice = game.status().text;
    check(twice.find("Jump (Player one)") != std::string::npos && twice.find("Jump (Player two)") != std::string::npos,
          "the group names the owner: " + twice);
    game.model.remove("one");
    game.model.remove("two");

    struct Count : Progress {
        double last = 0;
        void report(double fraction, const std::string&) override { last = fraction; }
    } progress;
    game.press("intro", progress);
    check(game.presses == 1 && progress.last == 1, "button hook");

    check(game.set("volume", "200"), "set");
    check(!game.play() && game.runs.empty() && view.shown == "game/volume", "an invalid value blocks Play");
    check(game.status().severity == Severity::Warning, "and shows in the status");
    game.set("volume", "40");
    check(game.play(), "play");
    check(view.closed, "the launcher closes after Play");
    check(game.runs.size() == 1, "one start");
    if (!game.runs.empty()) {
        same(game.runs[0].args, {"-data", s.game, "-renderer", "glide", "-window", "-speed", "2", "-traffic", "0"},
             "start command");
        same(game.runs[0].dir, s.dir, "working folder");
        check(!game.runs[0].wait, "no waiting for the game");
    }
    const std::string ini = read(s.ini);
    check(ini.find("; mine") == 0 && ini.find("future=1") != std::string::npos, "foreign lines stay: " + ini);
    check(ini.find("volume=40") != std::string::npos && ini.find("fullscreen=0") != std::string::npos &&
              ini.find("traffic=0") != std::string::npos && ini.find("renderer=glide") != std::string::npos,
          "changed values are written: " + ini);
    check(ini.find("jump") == std::string::npos, "untouched defaults are not written: " + ini);
    check(ini.find("speed") == std::string::npos, "a one-time switch is not remembered");
    check(!game.model.dirty() && game.may_close() && view.asked == 0, "nothing to ask after saving");
    game.set("jump", "Alt");
    view.answer = 2;
    check(!game.may_close() && view.asked == 1, "cancel keeps the window");
    view.answer = 1;
    check(game.may_close(), "discard closes");
    game.reset_defaults("game");
    check(game.model.value("volume") == "80", "defaults");
}

RE_TEST(launcher_refreshes_game_settings_when_left_open) {
    const Setup s;
    write(s.ini, "[display]\nrenderer=auto\nfullscreen=1\n");
    FakeView view;
    std::optional<int> exit_code;
    TestGame game(test_info(), view);
    game.candidate = s.game;
    game.start_watch_ms = 1;
    game.game_ended = [&] { return exit_code; };
    game.start(s.dir, {});
    game.model.add("game", Kind::Check, "close_on_play", "Close").with_default("0");

    check(game.play(), "first Play starts the game");
    re::sleep_ms(10);
    game.tick();  // the game is still running beyond the startup watch
    check(game.set("fullscreen", "0"), "the player edits a setting in the launcher");
    write(s.ini, "[display]\nrenderer=d3d9\nfullscreen=1\n");
    game.tick();
    same(game.model.value("renderer"), "auto", "the game still runs");
    exit_code = 0;
    game.tick(true);
    same(game.model.value("renderer"), "auto", "defer model changes while a launcher job is busy");
    game.tick();
    same(game.model.value("renderer"), "d3d9", "game exit refreshes the settings");
    check(game.model.find("fullscreen")->changed() && !view.closed, "the pending edit and window stay");

    // Another write reaches the file before Play, without another exit notification.
    write(s.ini, "[display]\nrenderer=glide\nfullscreen=1\n");
    check(game.play() && game.runs.size() == 2, "second Play starts the game");
    if (game.runs.size() == 2)
        same(game.runs.back().args, {"-data", s.game, "-renderer", "glide", "-window", "-traffic", "1"},
             "Play passes the latest game setting and the pending launcher edit");
}

RE_TEST(launcher_remembers_the_folder) {
    const Setup s;
    FakeView view;
    {
        TestGame game(test_info(), view);
        game.candidate = s.game;
        game.start(s.dir, {});
        check(!game.model.dirty() && game.may_close() && view.asked == 0, "a found folder is nothing to ask about");
        check(game.save() && read(s.ini).find("game") != std::string::npos, "and is remembered with the first save");
    }
    const std::string other = fresh("other game");
    write(join_path(other, "data/main.pak"), "x");
    const std::string before = read(s.ini);
    {
        TestGame game(test_info(), view);
        game.start(s.dir, {"-data", other});
        same(game.folder(), other, "-data wins");
        check(!game.model.dirty() && game.save(), "save");
        same(read(s.ini), before, "a folder named for one start is not remembered");
        check(game.set("game_dir", other + "x") && game.model.dirty(), "a folder the person picks is a change");
    }
}

namespace {
struct FlagGame : Launcher {
    using Launcher::Launcher;
    void declare() override {
        IniSpec own{"own", "own.ini"};
        own.read_unattended = true;
        add_ini(own);
        IniSpec engine{"engine", "engine.ini"};
        engine.beside_only = true;
        add_ini(engine);
        model.add("", Kind::Path, "game_dir", "Game folder").stored("own", "launcher", "folder");
        model.add("", Kind::Text, "name", "Name").stored("engine", "game", "name");
    }
};
}  // namespace

RE_TEST(launcher_ini_flags) {
    const std::string dir = fresh("flags"), game = fresh("flags game");
    const std::string own = "[launcher]\nfolder=" + game + "\n";
    write(join_path(dir, "own.ini"), own);
    write(join_path(dir, "engine.ini"), "[game]\nname=theirs\n");
    FakeView view;
    {
        FlagGame g(test_info(), view);
        g.start(dir, {"-background"});
        check(g.folder() == game, "the launcher's own file is read unattended: " + g.folder());
        write(join_path(dir, "own.ini"), own + "; changed\n");
        g.reload();
        check(g.folder() == game, "reload keeps the folder");
        write(join_path(dir, "own.ini"), own);
        check(g.model.value("name").empty(), "the settings of the person are not");
        check(g.set("name", "mine") && g.save(), "save");
        same(read(join_path(dir, "own.ini")), own, "and it is never written unattended");
    }
    set_env("ANVILTEST_GAME_BACKGROUND", "");
    // A folder in the place of the engine's file: the write fails, and there is no copy elsewhere.
    const std::string blocked = fresh("flags blocked");
    make_dirs(join_path(blocked, "engine.ini"));
    FlagGame g(test_info(), view);
    g.start(blocked, {});
    check(g.set("name", "mine") && !g.save(), "a failed write of a beside_only file is an error");
}

RE_TEST(launcher_unattended) {
    const Setup s;
    write(s.ini, "[display]\nrenderer=d3d9\n");
    FakeView view;
    {
        TestGame game(test_info(), view);
        game.start(s.dir, {"-data", s.game, "-shot", "a.png", "-tab", "video"});
        same(game.model.value("renderer"), "auto", "settings of the person are not read");
        check(game.run_switches() == 0 && view.shot == "a.png" && view.shown == "video/", "-shot and -tab");
    }
    {
        const std::string other = join_path(s.dir, "test.ini");
        TestGame game(test_info(), view);
        game.start(s.dir, {"-background", "-ini", other, "-data", s.game, "-set", "renderer=d3d9", "-set", "jump=W",
                           "-save", "-play"});
        check(game.run_switches() == 7, "-play waits and returns the exit code of the game");
        check(read(other).find("renderer = d3d9") != std::string::npos &&
                  read(other).find("jump = W") != std::string::npos,
              "-set -save writes the named file: " + read(other));
        check(!game.runs.empty() && game.runs[0].wait && game.runs[0].timeout_ms > 0, "waits with a limit");
        same(env_value("ANVILTEST_GAME_BACKGROUND"), "1", "the engine inherits the background mode");
        check(!view.closed && view.messages.empty(), "no window actions, no dialogs");
    }
    set_env("ANVILTEST_GAME_BACKGROUND", "");
    same(read(s.ini), "[display]\nrenderer=d3d9\n", "the settings file of the person is untouched");
    {
        TestGame game(test_info(), view);
        game.start(s.dir, {"-background", "-set", "nothing=1"});
        check(game.run_switches() == 2, "unknown setting");
    }
    {
        TestGame game(test_info(), view);
        game.start(s.dir, {"-background", "-what"});
        check(game.run_switches() == 2, "unknown switch");
    }
    {
        TestGame game(test_info(), view);
        game.start(s.dir, {"-background", "-play"});
        check(game.run_switches() == 3 && game.runs.empty(), "no game data");
    }
    {
        const std::string zip = join_path(s.dir, "pack.zip");
        write(zip, make_zip({{"pack/data.txt", "1", "", 0}}));
        TestGame game(test_info(), view);
        game.mods_dir = "mods";
        game.start(s.dir, {"-background", "-data", s.game, "-install", zip});
        check(game.run_switches() == 0, "-install");
        same(read(join_path(s.dir, "mods/pack/data.txt")), "1", "installed");
        check(read(join_path(s.dir, "mods/load_order.txt")).find("\npack\n") != std::string::npos, "and enabled");
    }
    set_env("ANVILTEST_GAME_BACKGROUND", "");
    {
        const std::string dump = join_path(s.dir, "dump.txt");
        TestGame game(test_info(), view);
        game.start(s.dir, {"-dump", dump, "-data", s.game, "-level", "a", "-level", "b", "-tab", "1"});
        check(game.run_switches() == 0 && view.shown == "video/", "-dump and a numbered tab");
        check(read(dump).find("-level a -level b") != std::string::npos, "list switches add up: " + read(dump));
    }
    set_env("ANVILTEST_GAME_BACKGROUND", "");
    {
        const std::string config = fresh("config");
        write(join_path(config, "game.ini"), "[display]\nrenderer=d3d9\n");
        TestGame game(test_info(), view);
        game.start(s.dir, {"-config", config, "-data", s.game});
        same(game.model.value("renderer"), "d3d9", "a game switch decides where the ini is");
        game.model.add("game", Kind::Check, "close_on_play", "Close");
        check(game.play() && !view.closed, "stays open if close_on_play is off");
    }
    set_env("ANVILTEST_GAME_BACKGROUND", "");
    {
        TestGame game(test_info(), view);
        game.mods_dir = "mods";
        game.start(s.dir, {"-background", "-set", "display.renderer=d3d9", "-set", "-speed=2x", "-set", "mods/pack=0"});
        check(game.run_switches() == 0 && game.model.value("renderer") == "d3d9" && game.model.value("speed") == "2x",
              "-set by ini key and by switch");
        check(game.mods.list().size() == 1 && !game.mods.list()[0].enabled, "-set of a mod");
    }
    check(view.messages.empty(), "nothing opened a dialog");
}

namespace {
// A game without any control: every "-set -name" is a switch for the engine.
struct PlainGame : Launcher {
    using Launcher::Launcher;
    std::vector<Run> runs;
    void declare() override { add_ini({"game", "plain.ini"}); }
    RunResult run_engine(const Run& r) override {
        runs.push_back(r);
        RunResult result;
        result.started = true;
        result.exit_code = 0;
        return result;
    }
};

// The sample launcher as an older version left it: settings of developer switches that were stored.
struct OldLantern : lantern::Lantern {
    using Lantern::Lantern;
    void declare() override {
        Lantern::declare();
        model.add("workshop", Kind::Check, "cheats", "Teleporter")
            .stored("game", "workshop", "cheats")
            .as_flag({"-cheats"});
        model.find("start_at")->stored("game", "workshop", "start_at");
    }
};
}  // namespace

RE_TEST(launcher_set_hands_developer_switches_to_the_game) {
    const Setup s;
    FakeView view;
    {
        PlainGame game(test_info(), view);
        game.start(s.dir, {"-background", "-set", "-level=m01", "-set", "-autopilot", "-set", "-god=", "-play"});
        check(game.run_switches() == 0, "no unknown setting");
        check(game.runs.size() == 1, "one start");
        if (!game.runs.empty())
            same(game.runs[0].args, {"-level", "m01", "-autopilot", "-god"}, "switches in the order given");
        check(game.command_preview().find("-level m01 -autopilot -god") != std::string::npos,
              "the preview shows them: " + game.command_preview());
    }
    {
        TestGame game(test_info(), view);
        game.candidate = s.game;
        game.start(s.dir, {"-background", "-set", "-zoom=2", "-set", "-speed=2x", "-set", "-fly", "-play"});
        check(game.run_switches() == 7, "a switch of a control and one of the game");
        same(game.model.value("speed"), "2x", "a switch a control has sets the control");
        if (!game.runs.empty())
            same(game.runs[0].args,
                 {"-data", s.game, "-renderer", "auto", "-fullscreen", "-speed", "2", "-traffic", "1", "-zoom", "2",
                  "-fly"},
                 "after the launcher's own arguments");
        check(read(s.ini).empty(), "nothing is stored");
    }
    for (const char* bad : {"nothing=1", "autopilot", "-"}) {
        PlainGame game(test_info(), view);
        game.start(s.dir, {"-background", "-set", bad, "-quit"});
        check(game.run_switches() == 2, std::string("still an error: ") + bad);
    }
    set_env("ANVILTEST_GAME_BACKGROUND", "");
}

RE_TEST(launcher_drops_the_developer_switches_of_older_versions) {
    const Setup s;
    write(join_path(s.game, "lantern.dat"), "x");
    const std::string ini = join_path(s.dir, "lantern.ini");
    const std::string old = "[game]\nweather=storm\n[workshop]\ncheats=1\nstart_at=reef\ngone=1\n";
    write(ini, old);
    set_env("LANTERN_BACKGROUND", "");
    Info info = lantern::info();
    info.id = "anvil-launcher-drop-test";
    FakeView view;
    OldLantern game(info, view);
    game.start(s.dir, {"-data", s.game});
    same(game.model.value("difficulty"), "storm", "a setting of the player is read");
    check(!game.model.checked("cheats") && game.model.value("start_at").empty(), "a developer switch is not");
    const std::string line = game.command_preview();
    check(line.find("-cheats") == std::string::npos && line.find("reef") == std::string::npos,
          "and does not reach the game: " + line);
    check(!game.model.dirty() && game.save(), "nothing to ask about");
    check(read(ini).find("cheats=1") != std::string::npos, "the line of the file stays: " + read(ini));
}
