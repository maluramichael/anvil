// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Testrahmen. Jede tests/test_*.cpp registriert Fälle mit
// RE_TEST(name) { ... } und prüft mit re::test::check(bedingung, text). Fälle bekommen den Spielordner als
// game_dir. RE_TEST_DATA(name) für Fälle, die Spieldaten brauchen: fehlen sie (GitHub), werden sie übersprungen und
// als "skipped" gemeldet, nicht als bestanden. RE_TEST_NEEDS(name, "pfad") für andere Voraussetzungen (z. B. lokale
// Aufnahmen des Originals): übersprungen, wenn Datei oder Ordner fehlen. main() liefert src/test_main.cpp.
#pragma once
#include "re/cpp17.h"
#include <string>
#include <vector>

namespace re {
namespace test {

using TestFn = void (*)(const std::string& game_dir);

struct Entry {
    const char* name;
    TestFn fn;
    bool needs_data;
    const char* needs_path;  // nullptr: keine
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

// Fortschrittszahl für tools/progress.py: done von total unter einem festen Schlüssel. Nur aufrufen, wenn der Fall
// die Zahl selbst nachgewiesen hat.
void progress(const std::string& key, long long done, long long total);

}  // namespace test
}  // namespace re

#define RE_TEST_CASE_(name, needs_data, needs_path)                                                  \
    static void name(const std::string& game_dir);                                                   \
    static const ::re::test::Registrar name##_registrar(#name, &(name), (needs_data), (needs_path)); \
    static void name(RE_MAYBE_UNUSED const std::string& game_dir)

#define RE_TEST(name) RE_TEST_CASE_(name, false, nullptr)
#define RE_TEST_DATA(name) RE_TEST_CASE_(name, true, nullptr)
#define RE_TEST_NEEDS(name, path) RE_TEST_CASE_(name, false, path)
