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

RE_TEST(menu_number_row_wraps) {
    std::vector<m::Entry> list = {
        {"map", "cheats", m::Kind::Number, nullptr, nullptr, 0, 0, 126, 1},
        {"tens", "cheats", m::Kind::Number, nullptr, nullptr, 0, 0, 10, 5},
        {"volume", "cheats", m::Kind::Number, nullptr, nullptr, 0, 0, 10, 5},
    };
    list[0].wrap = list[1].wrap = true;
    m::Menu menu(list, hooks());
    menu.open();
    menu.nav(m::Nav::Left);
    check(menu.value("map") == 126, "below min gives max");
    menu.nav(m::Nav::Right);
    check(menu.value("map") == 0, "past max gives min");
    menu.nav(m::Nav::Left);
    menu.nav(m::Nav::Activate);
    check(menu.value("map") == 0, "Activate wraps too");
    check(menu.type('9') && menu.type('9') && menu.type('9') && menu.commit() && menu.value("map") == 126,
          "a typed number is clamped");
    menu.nav(m::Nav::Down);
    menu.nav(m::Nav::Left);
    check(menu.value("tens") == 10, "step 5: 0 left gives 10");
    menu.nav(m::Nav::Right);
    check(menu.value("tens") == 0, "step 5: 10 right gives 0");
    menu.nav(m::Nav::Down);
    menu.nav(m::Nav::Left);
    check(menu.value("volume") == 0, "without wrap it stops at min");
    for (int i = 0; i < 3; ++i) menu.nav(m::Nav::Right);
    check(menu.value("volume") == 10, "without wrap it stops at max");
}

RE_TEST(menu_layout_and_hit_share_the_drawing_geometry) {
    m::Hooks h = hooks();
    h.hint = [](std::string_view id) { return std::string(id) == "scaling" ? "hint" : ""; };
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

namespace {

// One key list row between two ordinary rows.
std::vector<m::Entry> list_entries() {
    return {
        {"jump", "controls", m::Kind::KeyList, "keys", "jump", ' '},
        {"menu_key", "controls", m::Kind::Key, "keys", "menu", kF10},
    };
}

}  // namespace

RE_TEST(menu_key_list_adds_removes_and_stores_text) {
    MemoryIni ini;
    std::vector<std::string> texts;
    std::vector<int> counts;
    m::Hooks h = hooks();
    h.key_name = nullptr;
    h.changed = [&](const char*, int v) { counts.push_back(v); };
    m::Menu menu(list_entries(), h);
    m::Canvas c = measure();
    c.fill = [](int, int, int, int, std::uint32_t) {};
    c.text = [&](int, int, const std::string& t, std::uint32_t) { texts.push_back(t); };
    menu.load(ini.store());
    check(menu.keys("jump") == std::vector<int>{' '} && menu.value("jump") == 0, "missing: the default key");
    menu.open();
    const int closed_height = menu.layout(c, m::Menu::style(c, 640, 480)).window.h;
    menu.nav(m::Nav::Activate);
    menu.draw(c, 640, 480);
    check(menu.capturing() && texts.size() >= 2 && texts[texts.size() - 2] == "Same key removes" &&
              texts.back() == "Esc cancels" && menu.shown(*menu.rows()[0]) == "...",
          "the hint says how to remove a key or cancel");
    check(menu.capture(re::kVkEscape) && menu.keys("jump") == std::vector<int>{' '} && !menu.capturing(),
          "Esc keeps the binding");
    menu.nav(m::Nav::Activate);
    check(menu.capture(re::kVkBack) && menu.keys("jump") == std::vector<int>{' ', re::kVkBack} && !menu.capturing(),
          "Backspace can be bound");
    check(menu.shown(*menu.rows()[0]) == "Space,Backspace", "shown by name");
    menu.save(ini.store());
    check(ini.v["keys/jump"] == "Space,Backspace" && ini.v.size() == 1, "the store sees the text");
    menu.nav(m::Nav::Activate);
    menu.capture(' ');
    check(menu.keys("jump") == std::vector<int>{re::kVkBack} && counts == std::vector<int>{2, 1},
          "same key removes it");
    menu.nav(m::Nav::Activate);
    menu.capture(re::kVkBack);
    menu.save(ini.store());
    check(menu.keys("jump").empty() && ini.v["keys/jump"] == "none" && menu.shown(*menu.rows()[0]) == "none",
          "none left");
    check(menu.layout(c, m::Menu::style(c, 640, 480)).window.h == closed_height, "height does not jump");

    ini.v["keys/jump"] = "K,Space";
    menu.load(ini.store());
    check(menu.keys("jump") == std::vector<int>{'K', ' '}, "read back");
    ini.v["keys/jump"] = "nonsense";
    menu.load(ini.store());
    check(menu.keys("jump") == std::vector<int>{' '}, "invalid: the default key");
    menu.set_keys("jump", {'A', 'B'});
    menu.set("jump", 7);
    menu.save(ini.store());
    check(ini.v["keys/jump"] == "A,B" && menu.value("jump") == 0, "set_keys is saved, set leaves a list alone");
}

RE_TEST(menu_capture_moves_a_key_and_keeps_unbound_actions) {
    auto entries = list_entries();
    entries.push_back({"fire", "combat", m::Kind::KeyList, "keys", "fire", 'K'});
    MemoryIni ini;
    std::vector<std::string> texts;
    m::Canvas c = measure();
    c.fill = [](int, int, int, int, std::uint32_t) {};
    c.text = [&](int, int, const std::string& t, std::uint32_t) { texts.push_back(t); };
    std::vector<std::string> changed;
    auto h = hooks();
    h.changed = [&](const char* id, int) { changed.emplace_back(id); };
    m::Menu menu(entries, h);
    menu.load(ini.store());
    menu.open();
    menu.select(1, 0);
    menu.nav(m::Nav::Activate);
    check(menu.capture(' ') && menu.keys("jump").empty() && menu.keys("fire") == std::vector<int>{'K', ' '},
          "the latest capture owns Space across tabs");
    check(changed == std::vector<std::string>{"jump", "fire"}, "both changed rows notify the game");
    menu.nav(m::Nav::Activate);
    check(menu.capture(kF10) && menu.keys("fire") == std::vector<int>{'K', ' '}, "the menu key is reserved");
    menu.draw(c, 640, 480);
    check(texts.back() == "Menu key is reserved.", "the rejected capture shows a hint");
    menu.save(ini.store());
    check(ini.v["keys/jump"] == "none", "an unbound action has an explicit ini value");
    m::Menu restarted(entries, hooks());
    restarted.load(ini.store());
    restarted.open();
    check(restarted.keys("jump").empty() && restarted.shown(*restarted.rows()[0]) == "none" &&
              restarted.keys("fire") == std::vector<int>{'K', ' '},
          "the empty action and the new owner survive restart");

    ini.v["keys/jump"] = "Space";
    restarted.load(ini.store());
    restarted.draw(c, 640, 480);
    check(texts.back() == "Key also bound to another action.", "old duplicate bindings load and show a warning");
    restarted.set_exclusive_keys(false);
    restarted.set_keys("jump", {'J'});
    restarted.nav(m::Nav::Activate);
    restarted.capture(' ');
    check(restarted.keys("jump") == std::vector<int>{'J', ' '} && restarted.keys("fire") == std::vector<int>{'K', ' '},
          "games can opt out of moving keys");
    entries.back().key_set = "player 2";
    m::Menu two_players(entries, h);
    two_players.open();
    two_players.select(1, 0);
    two_players.nav(m::Nav::Activate);
    two_players.capture(' ');
    check(two_players.keys("jump") == std::vector<int>{' '} && two_players.keys("fire") == std::vector<int>{'K', ' '},
          "a different key set keeps the key");
}

RE_TEST(menu_rect_edges_right_half_and_describe) {
    const m::Rect r{10, 20, 101, 12};
    check(r.right() == 111 && r.bottom() == 32, "edges are the first pixel outside");
    m::Layout l;
    l.window = {0, 0, 200, 100};
    l.tabs = {{0, 0, 40, 12}};
    l.rows = {{0, 20, 100, 12}, {0, 32, 101, 12}};
    check(!m::hit(l, 49, 20).right_half && m::hit(l, 50, 20).right_half, "even width: from the middle pixel on");
    check(!m::hit(l, 49, 32).right_half && m::hit(l, 50, 32).right_half, "odd width: rounds down");
    check(!m::hit(l, 39, 0).right_half && !m::hit(l, 150, 90).right_half, "only rows have halves");
    check(m::describe(l) == "row 0: x=0 y=20 w=100 h=12\nrow 1: x=0 y=32 w=101 h=12\n", "one line per row");
    check(m::describe(m::Layout{}).empty(), "no rows, no lines");
}

RE_TEST(menu_row_with_a_file_uses_it) {
    const std::vector<m::Entry> rows = {
        {"a", "game", m::Kind::Toggle, "s", "a"},
        {"b", "game", m::Kind::Toggle, "s", "b", 0, 0, 1, 1, nullptr, false, "launcher"},
    };
    MemoryIni ini, other;
    m::Store s = ini.store();
    other.v["launcher/s/b"] = "1";
    s.read_file = [&](const char* file, const char* sec, const char* key) -> std::optional<std::string> {
        const auto it = other.v.find(std::string(file) + "/" + sec + "/" + key);
        return it == other.v.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
    s.write_file = [&](const char* file, const char* sec, const char* key, const std::string& val) {
        other.v[std::string(file) + "/" + sec + "/" + key] = val;
    };
    m::Menu menu(rows, hooks());
    menu.load(s);
    check(menu.value("a") == 0 && menu.value("b") == 1, "read by file name");
    menu.set("a", 1);
    menu.set("b", 0);
    menu.save(s);
    check(ini.v.size() == 1 && ini.v["s/a"] == "1" && other.v["launcher/s/b"] == "0", "written by file name");

    MemoryIni plain;
    plain.v["s/b"] = "1";
    m::Menu without(rows, hooks());
    without.load(plain.store());
    check(without.value("b") == 1, "a store without file members: read and write as before");
    without.set("b", 0);
    without.save(plain.store());
    check(plain.v["s/b"] == "0", "written through write");
}
