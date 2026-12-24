// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Internes Menü aller Spiele-Nachbauten. Aufbau, Navigation und Werte als
// Daten, Speichern über eine Ini-Schnittstelle des Spiels, Zeichnen nur über Rückrufe (Rechteck, Text) in virtuellen
// Pixeln mit einem Maßstab. Keine Spiellogik, keine Fensterfunktionen: jedes Spiel liefert seine Einträge,
// Beschriftungen (Sprache), Tastennamen und die Ini.
#pragma once
#include "re/cpp17.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include "re/optional.h"
#include <string>
#include "re/string_view.h"
#include <utility>
#include <vector>

namespace re {
namespace menu {

enum class Kind { Toggle, Choice, Number, Key, Action };

// Eine Zeile. id ist zugleich der Schlüssel für die Beschriftung (Hooks::label). Ohne section wird nichts gespeichert.
struct Entry {
    const char* id;
    const char* tab;
    Kind kind;
    const char* section = nullptr;
    const char* key = nullptr;
    int def = 0;   // Vorgabe: Toggle 0/1, Choice Index, Number Wert, Key Tastencode
    int min = 0;   // Number
    int max = 1;   // Number; Choice: Zahl der Namen minus eins
    int step = 1;  // Number
    // Choice: Namen wie in der Ini, zugleich Beschriftungsschlüssel. Toggle: wahlweise zwei Wörter der Ini {aus, an},
    // angezeigt wird weiter "off"/"on".
    const char* const* names = nullptr;
    bool developer = false;  // nur sichtbar, wenn die Entwicklerreiter frei sind (set_developer)
};

// Ini des Spiels. Unbekannte Schlüssel müssen beim Schreiben erhalten bleiben.
struct Store {
    std::function<re::optional<std::string>(const char* section, const char* key)> read;
    std::function<void(const char* section, const char* key, const std::string& value)> write;
};

struct Hooks {
    std::function<std::string(re::string_view id)> label;  // Sprache; leer: id selbst
    std::function<std::string(int vk)> key_name;            // Tastencode zu Name; leer: Zahl
    std::function<int(re::string_view name)> key_code;     // Name zu Tastencode, -1 unbekannt
    std::function<void(const char* id)> act;                // Action-Zeile ausgelöst
    // Der Spieler hat einen Wert geändert (nav, capture, commit), nie bei set und load.
    std::function<void(const char* id, int value)> changed;
    std::function<std::string(re::string_view id)> hint;  // Zeile unter der gewählten Zeile; leer: keine
};

struct Canvas {
    std::function<void(int x, int y, int w, int h, std::uint32_t argb)> fill;
    std::function<void(int x, int y, const std::string& text, std::uint32_t argb)> text;
    std::function<int(const std::string& text)> text_width;
    int char_h = 8;  // Zeilenhöhe der Schrift in virtuellen Pixeln
};

enum class Nav { Up, Down, Left, Right, PrevTab, NextTab, Activate, Back };

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// Maße des Fensters in virtuellen Pixeln. Es liegt in der Mitte von area und ist nie größer als area.
struct Style {
    Rect area;        // Fläche, z. B. nur das Spielfeld
    int width = 0;    // Fensterbreite
    int line = 0;     // Zeilenhöhe
    int pad = 0;      // Innenabstand und Abstand zwischen Reitern
    int value_x = 0;  // Wertspalte ab linkem Fensterrand; 0: Werte rechtsbündig
};

// Was draw zeichnet und hit trifft. Die Höhe richtet sich nach dem höchsten Reiter.
struct Layout {
    Rect window;
    std::vector<Rect> tabs;  // je sichtbarem Reiter, bei Platzmangel auf mehreren Zeilen
    std::vector<Rect> rows;  // je Zeile des gewählten Reiters, über die Fensterbreite
    Rect hint;               // nur mit Hooks::hint, sonst leer
};

struct Hit {
    enum class Area { Outside, Window, Tab, Row };
    Area area = Area::Outside;
    int index = -1;  // Reiter oder Zeile
};

inline Hit hit(const Layout& l, int x, int y) {
    if (!l.window.contains(x, y)) return {};
    for (std::size_t i = 0; i < l.tabs.size(); ++i)
        if (l.tabs[i].contains(x, y)) return {Hit::Area::Tab, static_cast<int>(i)};
    for (std::size_t i = 0; i < l.rows.size(); ++i)
        if (l.rows[i].contains(x, y)) return {Hit::Area::Row, static_cast<int>(i)};
    return {Hit::Area::Window, -1};
}

class Menu {
public:
    Menu(std::vector<Entry> entries, Hooks hooks) : entries_(std::move(entries)), hooks_(std::move(hooks)) {
        for (const Entry& e : entries_) values_.push_back(e.def);
        dirty_.assign(entries_.size(), false);
        enabled_.assign(entries_.size(), true);
    }

    // Im Hintergrundmodus und im Autopiloten false: das Menü öffnet dann nie.
    void set_allowed(bool on) {
        allowed_ = on;
        if (!on) close();
    }
    void set_developer(bool on) {
        const Entry* before = current();
        developer_ = on;
        reclamp(before);
    }

    bool is_open() const { return open_; }
    // first_tab: auf dem ersten Reiter beginnen statt dort, wo das Menü geschlossen wurde.
    void open(bool first_tab = false) {
        open_ = allowed_;
        if (first_tab) tab_ = row_ = 0;
        clamp();
    }
    void close() {
        open_ = capturing_ = false;
        typed_.clear();
    }
    void toggle() { open_ ? close() : open(); }
    bool capturing() const { return capturing_; }

    int value(const char* id) const {
        const int i = find(id);
        return i < 0 ? 0 : values_[static_cast<std::size_t>(i)];
    }
    void set(const char* id, int v) {
        const int i = find(id);
        if (i < 0) return;
        const auto n = static_cast<std::size_t>(i);
        const int fitted = fit(entries_[n], v);
        dirty_[n] = dirty_[n] || fitted != values_[n];
        values_[n] = fitted;
    }

    // Gesperrte Zeilen sind grau, werden übersprungen und lassen sich nicht ändern.
    void set_enabled(const char* id, bool on) {
        const Entry* before = current();
        const int i = find(id);
        if (i >= 0) enabled_[static_cast<std::size_t>(i)] = on;
        reclamp(before);
    }
    bool enabled(const Entry& e) const { return enabled_[index(e)]; }

    // Wählt Reiter und Zeile (Maus). false, wenn es den Reiter nicht gibt oder die Zeile fehlt oder gesperrt ist; bei
    // gültigem Reiter ist dann dessen erste freie Zeile gewählt, sofern der Reiter gewechselt hat.
    bool select(int tab, int row) {
        if (tab < 0 || tab >= static_cast<int>(tabs().size())) return false;
        const bool new_tab = tab != tab_;
        if (new_tab) {
            tab_ = tab, row_ = 0;
            capturing_ = false;
            typed_.clear();
            skip_disabled();
        }
        const std::vector<const Entry*> r = rows();
        if (row < 0 || row >= static_cast<int>(r.size()) || !enabled(*r[static_cast<std::size_t>(row)])) return false;
        if (row != row_) {
            row_ = row;
            capturing_ = false;
            typed_.clear();
        }
        return true;
    }

    // Zahl auf der gewählten Zeile tippen: Ziffern (und '-' bei negativem Minimum), dann commit oder Activate.
    // Back verwirft. true, wenn das Zeichen verbraucht wurde.
    bool type(char ch) {
        const Entry* e = current();
        if (!open_ || capturing_ || !e || e->kind != Kind::Number || !enabled(*e)) return false;
        const bool sign = ch == '-' && e->min < 0 && typed_.empty();
        if (!sign && (ch < '0' || ch > '9')) return false;
        if (typed_.size() < 10) typed_ += ch;
        return true;
    }
    void backspace() {
        if (!typed_.empty()) typed_.pop_back();
    }
    bool commit() {
        const Entry* e = current();
        if (typed_.empty() || !e) return false;
        const std::string t = std::exchange(typed_, {});
        if (t == "-") return false;
        const long long v = re::clamp<long long>(std::stoll(t), e->min, e->max);
        change(*e, static_cast<int>(v));
        return true;
    }
    const std::string& typing() const { return typed_; }

    std::vector<std::string> tabs() const {
        std::vector<std::string> t;
        for (const Entry& e : entries_)
            if (visible(e) && std::find(t.begin(), t.end(), e.tab) == t.end()) t.push_back(e.tab);
        return t;
    }
    std::vector<const Entry*> rows() const {
        std::vector<const Entry*> r;
        const std::vector<std::string> t = tabs();
        if (t.empty()) return r;
        for (const Entry& e : entries_)
            if (visible(e) && t[tab_] == e.tab) r.push_back(&e);
        return r;
    }
    int tab() const { return tab_; }
    int row() const { return row_; }

    void nav(Nav n) {
        if (!open_ || capturing_) {
            if (capturing_ && n == Nav::Back) capturing_ = false;
            return;
        }
        if (!typed_.empty()) {
            if (n == Nav::Activate) {
                commit();
                return;
            }
            typed_.clear();
            if (n == Nav::Back) return;
        }
        const std::vector<const Entry*> r = rows();
        const int count = static_cast<int>(r.size());
        const int tab_count = static_cast<int>(tabs().size());
        switch (n) {
            case Nav::Up:
                move(r, count - 1);
                break;
            case Nav::Down:
                move(r, 1);
                break;
            case Nav::PrevTab:
                tab_ = tab_count ? (tab_ + tab_count - 1) % tab_count : 0, row_ = 0;
                skip_disabled();
                break;
            case Nav::NextTab:
                tab_ = tab_count ? (tab_ + 1) % tab_count : 0, row_ = 0;
                skip_disabled();
                break;
            case Nav::Back:
                close();
                break;
            case Nav::Left:
                step(r, -1);
                break;
            case Nav::Right:
                step(r, +1);
                break;
            case Nav::Activate:
                step(r, +1, true);
                break;
        }
    }

    // Nächste Taste nach Activate auf einer Key-Zeile; true, wenn sie verbraucht wurde.
    bool capture(int vk) {
        if (!capturing_) return false;
        capturing_ = false;
        const Entry* e = current();
        if (e && enabled(*e)) change(*e, vk);
        return true;
    }

    // Werte aus der Ini; fehlende oder ungültige Werte gelten als Vorgabe.
    void load(const Store& s) {
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const Entry& e = entries_[i];
            if (!e.section || !e.key) continue;
            const re::optional<std::string> v = s.read(e.section, e.key);
            values_[i] = v ? parse(e, *v) : e.def;
            dirty_[i] = false;
        }
    }
    // Schreibt nur, was sich seit load (ohne load: seit der Vorgabe) geändert hat: ein Wert der Ini, den das Menü nicht
    // darstellen kann, bleibt so stehen.
    void save(const Store& s) const {
        for (std::size_t i = 0; i < entries_.size(); ++i)
            if (dirty_[i] && entries_[i].section && entries_[i].key)
                s.write(entries_[i].section, entries_[i].key, text(entries_[i], values_[i]));
    }

    // Anzeige des Wertes einer Zeile (Beschriftung über Hooks::label).
    std::string shown(const Entry& e) const {
        const int v = values_[index(e)];
        switch (e.kind) {
            case Kind::Toggle:
                return label(v ? "on" : "off");
            case Kind::Choice:
                return e.names ? label(e.names[re::clamp(v, 0, e.max)]) : std::to_string(v);
            case Kind::Number:
                return !typed_.empty() && &e == current() ? typed_ + "_" : std::to_string(v);
            case Kind::Key:
                return capturing_ && &e == current() ? "..." : key_name(v);
            case Kind::Action:
                return {};
        }
        return {};
    }

    // Maße wie bisher aus einem Maßstab: Fenster 160 * scale breit, Zeile (char_h + 2) * scale hoch.
    static Style style(const Canvas& c, int w, int h, int scale = 1) {
        return Style{{0, 0, w, h}, 160 * scale, (c.char_h + 2) * scale, 4 * scale, 0};
    }

    // Rechtecke aus derselben Rechnung wie draw; braucht von c nur text_width. Geschlossen: alles leer.
    Layout layout(const Canvas& c, const Style& s) const {
        Layout l;
        if (!open_) return l;
        const std::vector<std::string> t = tabs();
        const int w = std::min(s.area.w, s.width);
        int tx = s.pad, tab_line = 0;
        for (const std::string& id : t) {
            const int tw = c.text_width(label(id));
            if (tx > s.pad && tx + tw > w - s.pad) tx = s.pad, ++tab_line;
            l.tabs.push_back({tx, tab_line * s.line, tw + s.pad, s.line});
            tx += tw + s.pad;
        }
        std::size_t most = 0;
        for (const std::string& id : t)
            most = std::max(
                most, static_cast<std::size_t>(std::count_if(entries_.begin(), entries_.end(), [&](const Entry& e) {
                    return visible(e) && id == e.tab;
                })));
        // Reiterzeilen, eine Leerzeile, die Zeilen, wahlweise der Hinweis.
        // ponytail: ohne Rollen; passt der höchste Reiter nicht in area, ragen Zeilen heraus.
        const int rows_top = (tab_line + 2) * s.line;
        const int lines = tab_line + 2 + static_cast<int>(most) + (hooks_.hint ? 1 : 0);
        const int h = std::min(s.area.h, s.line * lines + s.pad * 2);
        l.window = {s.area.x + (s.area.w - w) / 2, s.area.y + (s.area.h - h) / 2, w, h};
        const int top = l.window.y + s.pad;
        for (Rect& r : l.tabs) r.x += l.window.x, r.y += top;
        const std::size_t count = rows().size();
        for (std::size_t i = 0; i < count; ++i)
            l.rows.push_back({l.window.x, top + rows_top + s.line * static_cast<int>(i), w, s.line});
        if (hooks_.hint) l.hint = {l.window.x, top + rows_top + s.line * static_cast<int>(most), w, s.line};
        return l;
    }

    // Reihenfolge der Aufrufe: Fensterfläche, Reiter, je Zeile Beschriftung und Wert, Hinweis.
    void draw(const Canvas& c, const Style& s) const {
        if (!open_) return;
        const Layout l = layout(c, s);
        const std::vector<std::string> t = tabs();
        const std::vector<const Entry*> r = rows();
        c.fill(l.window.x, l.window.y, l.window.w, l.window.h, 0xE0101018u);
        for (std::size_t i = 0; i < t.size(); ++i)
            c.text(l.tabs[i].x, l.tabs[i].y, label(t[i]), static_cast<int>(i) == tab_ ? 0xFFFFFFFFu : 0xFF808080u);
        for (std::size_t i = 0; i < r.size(); ++i) {
            const std::uint32_t color = !enabled(*r[i])               ? 0xFF606060u
                                        : static_cast<int>(i) == row_ ? 0xFFFFFF60u
                                                                      : 0xFFC0C0C0u;
            const int y = l.rows[i].y;
            c.text(l.window.x + s.pad, y, label(r[i]->id), color);
            const std::string v = shown(*r[i]);
            const int vx = s.value_x ? s.value_x : l.window.w - s.pad - c.text_width(v);
            c.text(l.window.x + vx, y, v, color);
        }
        const Entry* selected = current();
        const std::string hint = selected && hooks_.hint ? hooks_.hint(selected->id) : std::string();
        if (!hint.empty()) c.text(l.hint.x + s.pad, l.hint.y, hint, 0xFF808080u);
    }
    void draw(const Canvas& c, int w, int h, int scale = 1) const { draw(c, style(c, w, h, scale)); }

private:
    std::vector<Entry> entries_;
    Hooks hooks_;
    std::vector<int> values_;
    std::vector<bool> dirty_, enabled_;
    std::string typed_;
    bool allowed_ = true, open_ = false, developer_ = false, capturing_ = false;
    int tab_ = 0, row_ = 0;

    std::size_t index(const Entry& e) const { return static_cast<std::size_t>(&e - entries_.data()); }
    const Entry* current() const {
        const std::vector<const Entry*> r = rows();
        return row_ < static_cast<int>(r.size()) ? r[static_cast<std::size_t>(row_)] : nullptr;
    }
    // Wert durch den Spieler: wie set, dazu Hooks::changed.
    void change(const Entry& e, int v) {
        const int before = values_[index(e)];
        set(e.id, v);
        if (values_[index(e)] != before && hooks_.changed) hooks_.changed(e.id, values_[index(e)]);
    }
    // by Zeilen weiter (ringsum), gesperrte übersprungen.
    void move(const std::vector<const Entry*>& r, int by) {
        const int count = static_cast<int>(r.size());
        for (int i = 1; i <= count; ++i) {
            const int next = (row_ + by * i) % count;
            if (enabled(*r[static_cast<std::size_t>(next)])) {
                row_ = next;
                return;
            }
        }
    }
    void skip_disabled() {
        const Entry* e = current();
        if (e && !enabled(*e)) move(rows(), 1);
    }
    // Rückt die Auswahl dabei auf eine andere Zeile, verfallen Zahleneingabe und Tastenfang.
    void reclamp(const Entry* before) {
        clamp();
        if (current() == before) return;
        capturing_ = false;
        typed_.clear();
    }
    bool visible(const Entry& e) const { return developer_ || !e.developer; }
    int find(const char* id) const {
        for (std::size_t i = 0; i < entries_.size(); ++i)
            if (re::string_view(entries_[i].id) == id) return static_cast<int>(i);
        return -1;
    }
    std::string label(re::string_view id) const { return hooks_.label ? hooks_.label(id) : std::string(id); }
    std::string key_name(int vk) const { return hooks_.key_name ? hooks_.key_name(vk) : std::to_string(vk); }
    void clamp() {
        tab_ = std::min(tab_, std::max(0, static_cast<int>(tabs().size()) - 1));
        row_ = std::min(row_, std::max(0, static_cast<int>(rows().size()) - 1));
        skip_disabled();
    }
    static int fit(const Entry& e, int v) {
        switch (e.kind) {
            case Kind::Toggle:
                return v ? 1 : 0;
            case Kind::Choice:
                return re::clamp(v, 0, e.max);
            case Kind::Number:
                return re::clamp(v, e.min, e.max);
            default:
                return v;
        }
    }
    void step(const std::vector<const Entry*>& r, int dir, bool activate = false) {
        if (row_ >= static_cast<int>(r.size())) return;
        const Entry& e = *r[static_cast<std::size_t>(row_)];
        if (!enabled(e)) return;
        if (e.kind == Kind::Action) {
            if (activate && hooks_.act) hooks_.act(e.id);
        } else if (e.kind == Kind::Key) {
            capturing_ = activate;
        } else if (e.kind == Kind::Toggle) {
            change(e, value(e.id) ? 0 : 1);
        } else if (e.kind == Kind::Choice) {  // ringsum
            change(e, (value(e.id) + dir + e.max + 1) % (e.max + 1));
        } else {
            change(e, value(e.id) + dir * e.step);
        }
    }
    int parse(const Entry& e, const std::string& s) const {
        if (e.kind == Kind::Choice && e.names) {
            for (int i = 0; i <= e.max; ++i)
                if (s == e.names[i]) return i;
            return e.def;
        }
        if (e.kind == Kind::Key) {
            const int vk = hooks_.key_code ? hooks_.key_code(s) : -1;
            return vk < 0 ? e.def : vk;
        }
        if (e.kind == Kind::Toggle && e.names) {
            if (s == e.names[0]) return 0;
            if (s == e.names[1]) return 1;
        }
        try {
            std::size_t used = 0;
            const int v = std::stoi(s, &used);
            const bool bad = used != s.size() || (e.kind == Kind::Toggle && (v < 0 || v > 1)) ||
                             (e.kind == Kind::Number && (v < e.min || v > e.max));
            return bad ? e.def : v;
        } catch (...) {
            return e.def;
        }
    }
    std::string text(const Entry& e, int v) const {
        if (e.kind == Kind::Choice && e.names) return e.names[re::clamp(v, 0, e.max)];
        if (e.kind == Kind::Toggle && e.names) return e.names[v ? 1 : 0];
        if (e.kind == Kind::Key) return key_name(v);
        return std::to_string(v);
    }
};

}  // namespace menu
}  // namespace re
