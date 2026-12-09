// SPDX-License-Identifier: Apache-2.0
// Gerüst des internen Menüs (re/menu.h, HANDBUCH.md Abschnitt 37): Navigation, Werte aus und in die ini,
// Entwicklerreiter, Nie-öffnen, Zeichnen über Rückrufe. Aus re-evermore tests/test_menu.cpp, ohne Spielteile.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "re/menu.h"
#include "re/test.h"

using re::test::check;
namespace m = re::menu;

namespace {

constexpr int kF10 = 0x79;  // VK_F10, ohne windows.h: das Gerüst kennt nur Zahlen
constexpr int kF11 = 0x7A;
constexpr const char* kModes[] = {"window", "borderless", "exclusive"};

std::vector<m::Entry> entries() {
    return {
        {"mode", "graphics", m::Kind::Choice, "display", "mode", 0, 0, 2, 1, kModes},
        {"integer", "graphics", m::Kind::Toggle, "display", "integer", 1},
        {"volume", "sound", m::Kind::Number, "sound", "volume", 5, 0, 10, 5},
        {"menu_key", "controls", m::Kind::Key, "keys", "menu", kF10},
        {"god_mode", "developer", m::Kind::Toggle, nullptr, nullptr, 0, 0, 1, 1, nullptr, true},
    };
}

m::Hooks hooks() {
    m::Hooks h;
    h.key_name = [](int vk) { return vk == kF10 ? std::string("F10") : vk == kF11 ? "F11" : std::to_string(vk); };
    h.key_code = [](std::string_view n) { return n == "F10" ? kF10 : n == "F11" ? kF11 : -1; };
    return h;
}

// Ini im Speicher; Schlüssel, die das Menü nicht kennt, bleiben stehen.
struct MemoryIni {
    std::map<std::string, std::string> v;
    m::Store store() {
        m::Store s;
        s.read = [this](const char* sec, const char* key) -> std::optional<std::string> {
            const auto it = v.find(std::string(sec) + "/" + key);
            return it == v.end() ? std::nullopt : std::optional<std::string>(it->second);
        };
        s.write = [this](const char* sec, const char* key, const std::string& val) {
            v[std::string(sec) + "/" + key] = val;
        };
        return s;
    }
};

}  // namespace

RE_TEST(menu_navigates_tabs_rows_and_values) {
    m::Menu menu(entries(), hooks());
    menu.open();
    check(menu.is_open() && menu.tabs() == std::vector<std::string>{"graphics", "sound", "controls"},
          "Reiter in der Reihenfolge der Einträge, der Entwicklerreiter fehlt");
    menu.nav(m::Nav::Right);  // mode: window -> borderless
    menu.nav(m::Nav::Left);
    menu.nav(m::Nav::Left);  // ringsum auf exclusive
    check(menu.value("mode") == 2, "Auswahl läuft ringsum");
    menu.nav(m::Nav::Down);
    menu.nav(m::Nav::Activate);
    check(menu.value("integer") == 0, "Aktivieren schaltet den Haken um");
    menu.nav(m::Nav::NextTab);
    for (int i = 0; i < 4; ++i) menu.nav(m::Nav::Right);
    check(menu.value("volume") == 10, "Zahl bleibt an der Grenze (5 + 4 * 5 begrenzt auf 10)");
    menu.nav(m::Nav::NextTab);
    menu.nav(m::Nav::Activate);
    check(menu.capturing() && menu.shown(*menu.rows()[0]) == "...",
          "Aktivieren auf einer Tastenzeile fängt die nächste Taste");
    check(menu.capture(kF11) && menu.value("menu_key") == kF11 && !menu.capturing(), "Taste übernommen");
    menu.nav(m::Nav::Back);
    check(!menu.is_open(), "Zurück schließt");
    menu.set_developer(true);
    check(menu.tabs().back() == "developer", "Entwicklerreiter nur nach set_developer");
}

RE_TEST(menu_ini_round_trip_keeps_unknown_keys) {
    MemoryIni ini;
    ini.v["display/mode"] = "exclusive";
    ini.v["display/integer"] = "7";  // außerhalb des Bereichs: Vorgabe
    ini.v["keys/menu"] = "F11";
    ini.v["display/unknown"] = "bleibt";
    m::Menu menu(entries(), hooks());
    menu.load(ini.store());
    check(menu.value("mode") == 2 && menu.value("integer") == 1 && menu.value("volume") == 5 &&
              menu.value("menu_key") == kF11,
          "Werte gelesen, ungültige und fehlende gelten als Vorgabe");
    menu.set("volume", 3);
    menu.save(ini.store());
    check(ini.v["sound/volume"] == "3" && ini.v["display/mode"] == "exclusive" && ini.v["keys/menu"] == "F11" &&
              ini.v["display/unknown"] == "bleibt" && ini.v.count("/") == 0 && ini.v.size() == 5,
          "geschrieben wie gelesen, unbekannter Schlüssel und Zeilen ohne Ini-Schlüssel unberührt");
}

RE_TEST(menu_never_opens_when_not_allowed) {
    m::Menu menu(entries(), hooks());
    menu.set_allowed(false);
    menu.open();
    menu.toggle();
    check(!menu.is_open(), "Hintergrundmodus und Autopilot: das Menü öffnet nie");
}

RE_TEST(menu_draws_through_callbacks_in_virtual_pixels) {
    m::Menu menu(entries(), hooks());
    std::vector<std::string> texts;
    int fills = 0;
    m::Canvas c;
    c.fill = [&](int, int, int, int, std::uint32_t) { ++fills; };
    c.text = [&](int, int, const std::string& t, std::uint32_t) { texts.push_back(t); };
    c.text_width = [](const std::string& t) { return static_cast<int>(t.size()) * 8; };
    menu.draw(c, 320, 240);
    check(fills == 0 && texts.empty(), "geschlossen: nichts gezeichnet");
    menu.open();
    menu.draw(c, 320, 240, 2);
    check(
        fills == 1 && texts.size() == 3 + 2 * 2 && texts[0] == "graphics" && texts[3] == "mode" && texts[4] == "window",
        "Fenster, Reiter, Zeilen mit Beschriftung und Wert");
}
