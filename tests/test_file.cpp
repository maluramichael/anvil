// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include <chrono>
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
