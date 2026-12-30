// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Test framework. Every tests/test_*.cpp registers cases with
// RE_TEST(name) { ... } and checks with re::test::check(condition, text). Cases get the game folder as
// game_dir. RE_TEST_DATA(name) for cases that need game data: if it is missing (GitHub), they are skipped and
// reported as "skipped", not as passed. RE_TEST_NEEDS(name, "path") for other prerequisites (e.g. local
// recordings of the original): skipped if the file or folder is missing. main() comes from src/test_main.cpp.
#pragma once
#include <string>
#include <vector>

namespace re::test {

using TestFn = void (*)(const std::string& game_dir);

struct Entry {
    const char* name;
    TestFn fn;
    bool needs_data;
    const char* needs_path;  // nullptr: none
};

inline std::vector<Entry>& registry() {
    static std::vector<Entry> entries;
    return entries;
}

struct Registrar {
    Registrar(const char* name, TestFn fn, bool needs_data, const char* needs_path = nullptr) {
        registry().push_back({name, fn, needs_data, needs_path});
    }
};

void check(bool ok, const std::string& what);

// Progress number for tools/progress.py: done of total under a fixed key. Only call it if the case
// has proven the number itself.
void progress(const std::string& key, long long done, long long total);

}  // namespace re::test

#define RE_TEST_CASE_(name, needs_data, needs_path)                                                  \
    static void name(const std::string& game_dir);                                                   \
    static const ::re::test::Registrar name##_registrar(#name, &(name), (needs_data), (needs_path)); \
    static void name([[maybe_unused]] const std::string& game_dir)

#define RE_TEST(name) RE_TEST_CASE_(name, false, nullptr)
#define RE_TEST_DATA(name) RE_TEST_CASE_(name, true, nullptr)
#define RE_TEST_NEEDS(name, path) RE_TEST_CASE_(name, false, path)
