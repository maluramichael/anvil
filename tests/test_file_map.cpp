// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include <chrono>
#include <stdexcept>
#include <string>
#include <vector>

#include "re/file.h"
#include "re/test.h"

using namespace re;
using re::test::check;

namespace {

// A new file with an umlaut in folder and name.
std::string fresh_file(const std::string& name, const std::string& content) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::string dir = join_path(executable_dir(), "map test \xc3\xb6");
    const std::string path = join_path(dir, "\xc3\xbc " + name + std::to_string(stamp));
    check(write_file(path, content), "write " + path);
    return path;
}

std::vector<uint8_t> bytes_of(ByteView v) {
    return std::vector<uint8_t>(v.begin(), v.end());
}

// The call throws std::runtime_error and the text names the path.
template <class Call>
bool throws_naming(const std::string& path, Call call) {
    try {
        call();
    } catch (const std::runtime_error& e) {
        return std::string(e.what()).find(path) != std::string::npos;
    }
    return false;
}

}  // namespace

RE_TEST(file_map_same_bytes_as_load_file) {
    const std::string path = fresh_file("data", std::string("ab\0\r\ncd", 7));
    const MappedFile first(path);
    const MappedFile second(path);
    check(first.path() == path, "path");
    check(bytes_of(first.view()) == load_file(path), "mapped bytes");
    check(bytes_of(second.view()) == load_file(path), "a second mapping of the same file");
}

RE_TEST(file_map_empty_and_missing) {
    const std::string empty = fresh_file("empty", "");
    check(MappedFile(empty).view().empty(), "an empty file gives an empty view");
    check(RandomAccessFile(empty).size() == 0, "size of an empty file");
    check(RandomAccessFile(empty).read_up_to(0, 8).empty(), "nothing to read in an empty file");

    const std::string missing = empty + ".none";
    check(throws_naming(missing, [&] { MappedFile file(missing); }), "mapping a missing file names it");
    check(throws_naming(missing, [&] { RandomAccessFile file(missing); }), "opening a missing file names it");
    const std::string folder = parent_dir(empty);
    check(throws_naming(folder, [&] { MappedFile file(folder); }), "a folder is not mapped");
    check(throws_naming(folder, [&] { RandomAccessFile file(folder); }), "a folder is not opened");
}

RE_TEST(file_map_random_access) {
    const std::string path = fresh_file("random", "0123456789");
    const RandomAccessFile file(path);
    check(file.size() == 10 && file.path() == path, "size and path");
    check(file.read_at(7, 3) == std::vector<uint8_t>{'7', '8', '9'}, "the last bytes");
    check(file.read_at(2, 2) == std::vector<uint8_t>{'2', '3'}, "back to an earlier position");
    check(file.read_at(10, 0).empty(), "nothing at the end");
    char two[2] = {};
    file.read_at(4, two, 2);
    check(two[0] == '4' && two[1] == '5', "into a buffer");
    check(throws_naming(path, [&] { file.read_at(8, 3); }), "one byte past the end");
    check(throws_naming(path, [&] { file.read_at(8, two, 3); }), "one byte past the end, into a buffer");
    check(throws_naming(path, [&] { file.read_at(11, 0); }), "offset behind the end");
    check(file.read_up_to(8, 100) == std::vector<uint8_t>{'8', '9'}, "the short rest");
    check(file.read_up_to(1, 2) == std::vector<uint8_t>{'1', '2'}, "not more than asked");
    check(file.read_up_to(20, 4).empty(), "nothing behind the end");
}
