// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include <chrono>
#include <stdexcept>
#include <string>
#include <vector>

#include "re/file.h"
#include "re/log.h"
#include "re/test.h"

using namespace re;
using re::test::check;

namespace {

std::string fresh(const std::string& name) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::string dir = join_path(join_path(executable_dir(), "file test \xc3\xb6"), name + std::to_string(stamp));
    check(make_dirs(dir), "folder " + dir);
    return dir;
}

}  // namespace

RE_TEST(file_names_outside_ascii) {
    const std::string dir = fresh("names");
    // An umlaut and a Cyrillic name, the second one is in no western ANSI code page.
    for (const std::string name : {"\xc3\xbc.txt", "\xd1\x84\xd0\xb0\xd0\xb9\xd0\xbb.txt"}) {
        const std::string path = join_path(dir, name);
        check(write_file(path, "a\nb"), "write " + name);
        std::string data;
        check(read_file(path, &data) && data == "a\nb", "read " + name);
        check(file_size(path) == 3, "size, bytes and not text mode: " + name);
        check(file_name(path) == name, "file name " + name);
    }
    check(list_dir(dir, false).size() == 2, "both listed, no temporary file left");
}

RE_TEST(file_write_over_and_find) {
    const std::string dir = fresh("over");
    const std::string path = join_path(dir, "DATA/Sub/File.BIN");
    check(write_file(path, "first, and longer"), "write");
    check(write_file(path, "second"), "write over an existing file");
    std::string data;
    check(read_file(path, &data) && data == "second", "the new content");
    check(!find_nocase(dir, "data/sub/file.bin").empty(), "case does not matter");
    check(find_nocase(dir, "data/sub/none.bin").empty(), "a missing file gives nothing");
    check(write_file(join_path(dir, "empty.dat"), ""), "empty file");
    check(missing_file(dir, {"data/sub/file.bin", "empty.dat"}) == "empty.dat", "an empty file counts as missing");
    check(!write_file(join_path(dir, "empty.dat/below"), "x"), "a file is no folder");
}

RE_TEST(file_log_in_folder_outside_ascii) {
    const std::string path = join_path(fresh("log \xc3\xa4"), "game.log");
    log_open(path);
    log_line("hello");
    log_open(std::string());  // closes the file
    std::string data;
    check(read_file(path, &data) && data.find("hello") == 0, "the log is there");
}

RE_TEST(file_load_throws_with_the_path) {
    const std::string dir = fresh("load");
    const std::string path = join_path(dir, "\xc3\xbc.bin");
    check(write_file(path, "a\nb"), "write");
    check(load_file(path) == std::vector<uint8_t>({'a', '\n', 'b'}), "the bytes");
    check(write_file(path, ""), "empty");
    check(load_file(path).empty(), "an empty file");
    for (const std::string& bad : {join_path(dir, "none.bin"), dir}) {
        bool threw = false;
        try {
            load_file(bad);
        } catch (const std::runtime_error& e) {
            threw = std::string(e.what()).find(bad) != std::string::npos;
        }
        check(threw, "throws and names " + bad);
    }
}

RE_TEST(file_copy_replace_remove) {
    const std::string dir = fresh("copy");
    const std::string from = join_path(dir, "\xc3\xbc from");
    const std::string to = join_path(dir, "\xc3\xb6 to");
    check(write_file(from, "new"), "write");
    check(copy_file(from, to, false), "copy to a new file");
    check(write_file(to, "old"), "write");
    check(!copy_file(from, to, false), "no overwrite");
    std::string data;
    check(read_file(to, &data) && data == "old", "the target is untouched");
    check(copy_file(from, to, true), "overwrite");
    check(read_file(to, &data) && data == "new", "overwritten");
    check(!copy_file(join_path(dir, "none"), to, true), "a missing source");
    check(file_exists(to), "keeps the target");
    check(!copy_file(from, join_path(dir, "none/to"), true), "no folder is made");
    check(!replace_file(join_path(dir, "none"), to), "nothing to rename");
    check(write_file(from, "moved"), "write");
    check(replace_file(from, to), "rename over an existing file");
    check(!file_exists(from) && read_file(to, &data) && data == "moved", "renamed");
    check(!remove_dir(dir), "a folder with a file stays");
    check(!remove_file(dir), "remove_file removes no folder");
    check(remove_file(to) && !file_exists(to), "removed");
    check(remove_file(to), "true if it was not there");
    check(remove_file(join_path(dir, "none/to")), "also without its folder");
    check(list_dir(dir, false).empty(), "no temporary file left");
    check(remove_dir(dir) && !dir_exists(dir), "the empty folder goes");
    check(!remove_dir(dir), "it was not there");
}

RE_TEST(file_native_path) {
#ifdef _WIN32
    check(native_path("a//b\\./..\\c/") == "a//b\\./..\\c/", "unchanged on Windows");
#else
    const std::string dir = fresh("native");
    check(make_dirs(join_path(dir, "a/b")), "folders");
    check(native_path(dir + "/a//b/") == dir + "/a/b/", "one separator, the trailing one stays");
    check(native_path(dir + "//a\\b") == dir + "/a/b", "backslashes become slashes");
    const std::string dots = native_path(dir + "/a/./b/../b");
    check(dots.find("./") != std::string::npos && dots.find("../") != std::string::npos, "dots stay: " + dots);
#ifdef __linux__
    check(write_file(join_path(dir, "data/file.BIN"), "x"), "write");
    check(native_path(dir + "/Data\\FILE.bin") == dir + "/data/file.BIN", "spelled as on disk");
    check(native_path(dir + "/./DATA/../Data/new") == dir + "/./data/../data/new", "also around dots");
#endif
#endif
}

RE_TEST(file_program_dir) {
    check(program_dir_for("/x/game", "/home", "game", "data.bin") == "/x/game", "no app: the folder of the program");
    const std::string root = fresh("bundle");
    const std::string exe = root + "/Game.app/Contents/MacOS";
    const std::string home = join_path("/home", "Games/game");
    check(program_dir_for(exe, "/home", "game", "Data/marker.bin") == home, "nothing beside the app");
    check(write_file(join_path(root, "Data/marker.bin"), "x"), "marker");
    check(program_dir_for(exe, "/home", "game", "Data/marker.bin") == root, "the files beside the app");
    check(program_dir("game", "data.bin") == executable_dir(), "the tests are no app");
}
