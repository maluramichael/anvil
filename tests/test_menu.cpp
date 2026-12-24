// SPDX-License-Identifier: Apache-2.0
// Gerüst des internen Menüs (re/menu.h, HANDBUCH.md Abschnitt 37): Navigation, Werte aus und in die ini,
// Entwicklerreiter, Nie-öffnen, Zeichnen über Rückrufe. Aus re-evermore tests/test_menu.cpp, ohne Spielteile.
#include <cstdint>
#include <map>
#include "re/optional.h"
#include <string>
#include "re/string_view.h"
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
    h.key_code = [](re::string_view n) { return n == "F10" ? kF10 : n == "F11" ? kF11 : -1; };
    return h;
}

// Ini im Speicher; Schlüssel, die das Menü nicht kennt, bleiben stehen.
struct MemoryIni {
    std::map<std::string, std::string> v;
    m::Store store() {
        m::Store s;
        s.read = [this](const char* sec, const char* key) -> re::optional<std::string> {
            const auto it = v.find(std::string(sec) + "/" + key);
            return it == v.end() ? re::nullopt : re::optional<std::string>(it->second);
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
    check(ini.v["display/integer"] == "7", "unveränderte Einträge werden nicht geschrieben");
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

namespace {

constexpr const char* kScaling[] = {"einpassen", "ganzzahlig"};

std::vector<m::Entry> rows_entries() {
    return {
        {"scaling", "graphics", m::Kind::Toggle, "display", "scaling", 0, 0, 1, 1, kScaling},
        {"load", "graphics", m::Kind::Action},
        {"type", "graphics", m::Kind::Number, "cheat", "type", 0, 0, 999999},
        {"volume", "sound", m::Kind::Number, "sound", "volume", 5, -10, 10},
    };
}

// Schrift mit 8 Pixeln je Zeichen.
m::Canvas measure() {
    m::Canvas c;
    c.text_width = [](const std::string& t) { return static_cast<int>(t.size()) * 8; };
    return c;
}

}  // namespace

RE_TEST(menu_toggle_reads_and_writes_two_words) {
    MemoryIni ini;
    ini.v["display/scaling"] = "ganzzahlig";
    m::Menu menu(rows_entries(), hooks());
    menu.load(ini.store());
    check(menu.value("scaling") == 1 && menu.shown(*menu.rows()[0]) == "on", "Wort der Ini gelesen, angezeigt wird on");
    menu.open();
    menu.nav(m::Nav::Activate);
    menu.save(ini.store());
    check(ini.v["display/scaling"] == "einpassen" && ini.v.size() == 1, "zurück als Wort, sonst nichts geschrieben");
}

RE_TEST(menu_disabled_rows_are_skipped_and_changes_reported) {
    std::vector<std::string> seen;
    m::Hooks h = hooks();
    h.changed = [&](const char* id, int v) { seen.push_back(std::string(id) + "=" + std::to_string(v)); };
    h.act = [&](const char* id) { seen.push_back(id); };
    m::Menu menu(rows_entries(), h);
    menu.set("volume", 3);
    menu.set_enabled("load", false);
    menu.open();
    menu.nav(m::Nav::Down);
    check(menu.row() == 2, "gesperrte Zeile übersprungen");
    menu.nav(m::Nav::Up);
    check(menu.row() == 0 && !menu.select(0, 1) && menu.row() == 0, "auch rückwärts und mit select");
    menu.set_enabled("scaling", false);
    check(menu.row() == 2, "wird die gewählte Zeile gesperrt, rückt die Auswahl weiter");
    menu.nav(m::Nav::Right);
    check(seen == std::vector<std::string>{"type=1"}, "changed nur durch den Spieler, nicht durch set");
}

RE_TEST(menu_types_numbers_and_clamps) {
    m::Menu menu(rows_entries(), hooks());
    menu.open();
    check(!menu.type('1'), "nur auf einer Zahlenzeile");
    check(menu.select(0, 2) && menu.type('4') && menu.type('2') && !menu.type('x') && !menu.type('-'), "Ziffern");
    menu.backspace();
    check(menu.typing() == "4" && menu.shown(*menu.rows()[2]) == "4_", "Eingabe sichtbar");
    menu.nav(m::Nav::Activate);
    check(menu.value("type") == 4 && menu.typing().empty(), "Activate übernimmt");
    for (int i = 0; i < 12; ++i) menu.type('9');
    check(menu.commit() && menu.value("type") == 999999, "begrenzt auf max");
    menu.type('7');
    menu.nav(m::Nav::Back);
    check(menu.is_open() && menu.value("type") == 999999 && menu.typing().empty(), "Back verwirft, Menü bleibt offen");
    check(menu.select(1, 0) && menu.type('-') && menu.type('3') && menu.commit() && menu.value("volume") == -3,
          "negative Zahl bei negativem Minimum");
}

RE_TEST(menu_layout_and_hit_share_the_drawing_geometry) {
    m::Hooks h = hooks();
    h.hint = [](re::string_view id) { return std::string(id) == "scaling" ? "hint" : ""; };
    m::Menu menu(rows_entries(), h);
    m::Canvas c = measure();
    std::vector<m::Rect> texts;
    c.fill = [](int, int, int, int, std::uint32_t) {};
    c.text = [&](int x, int y, const std::string&, std::uint32_t) { texts.push_back({x, y, 0, 0}); };
    const m::Style s{{100, 0, 400, 300}, 200, 12, 4, 120};
    check(menu.layout(c, s).window.w == 0, "geschlossen: leer");
    menu.open();
    const m::Layout l = menu.layout(c, s);
    menu.draw(c, s);
    check(l.window.x == 200 && l.window.w == 200 && l.window.h == 12 * 6 + 8, "Mitte der Fläche, Höhe mit Hinweis");
    check(texts.size() == 2 + 3 * 2 + 1 && texts[0].x == l.tabs[0].x && texts[2].y == l.rows[0].y &&
              texts[3].x == l.window.x + 120 && texts.back().y == l.hint.y,
          "draw zeichnet an den Stellen von layout, Wertspalte und Hinweis");
    const m::Hit tab = m::hit(l, l.tabs[1].x + 1, l.tabs[1].y + 1), row = m::hit(l, l.rows[2].x + 1, l.rows[2].y);
    check(tab.area == m::Hit::Area::Tab && tab.index == 1 && row.area == m::Hit::Area::Row && row.index == 2 &&
              m::hit(l, 0, 0).area == m::Hit::Area::Outside,
          "Treffer auf Reiter, Zeile und daneben");
    check(menu.select(1, 0) && menu.layout(c, s).window.h == l.window.h, "Höhe bleibt beim Reiterwechsel");
    m::Style narrow = s;
    narrow.width = 100;
    const m::Layout n = menu.layout(c, narrow);
    check(n.tabs[1].y == n.tabs[0].y + 12 && n.rows[0].y == l.rows[0].y - l.window.y + n.window.y + 12,
          "schmales Fenster: Reiter umbrechen, die Zeilen rücken nach");
    menu.close();
    menu.open();
    check(menu.tab() == 1, "open behält den Reiter");
    menu.open(true);
    check(menu.tab() == 0 && menu.row() == 0, "open(true) beginnt vorn");
}
