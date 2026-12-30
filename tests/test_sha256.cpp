// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include <chrono>
#include <string>

#include "re/file.h"
#include "re/sha256.h"
#include "re/test.h"

using namespace re;
using re::test::check;

namespace {

// FIPS 180-4 example messages.
const char* const kEmpty = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
const char* const kAbc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const char* const kMillionA = "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0";

std::string folder() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::string dir = join_path(join_path(executable_dir(), "sha256 test \xc3\xb6"), std::to_string(stamp));
    check(make_dirs(dir), "folder " + dir);
    return dir;
}

}  // namespace

RE_TEST(sha256_known_vectors) {
    check(sha256_hex("", 0) == kEmpty, "nothing");
    check(sha256_hex(nullptr, 0) == kEmpty, "nothing without a pointer");
    check(sha256_hex("abc", 3) == kAbc, "abc");
    const std::string million(1000000, 'a');
    check(sha256_hex(million.data(), million.size()) == kMillionA, "a million times a");
}

RE_TEST(sha256_of_a_file) {
    const std::string dir = folder();
    const std::string path = join_path(dir, "\xc3\xbc.bin");
    check(write_file(path, std::string(1000000, 'a')), "write");
    check(sha256_file(path) == kMillionA, "more than one piece, umlaut in the name");
    check(write_file(path, ""), "write empty");
    check(sha256_file(path) == kEmpty, "an empty file");
    check(sha256_file(join_path(dir, "missing.bin")).empty(), "a missing file gives nothing");
    check(sha256_file(dir).empty(), "a folder gives nothing");
}
