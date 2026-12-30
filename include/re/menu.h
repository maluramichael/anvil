// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Internal menu of all game rebuilds. Layout, navigation and values as
// data, saving through an ini interface of the game, drawing only through callbacks (rectangle, text) in virtual
// pixels with one scale. No game logic, no window functions: every game supplies its entries,
// labels (language), key names and the ini.
#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace re::menu {

enum class Kind { Toggle, Choice, Number, Key, Action };

// One row. id is also the key for the label (Hooks::label). Without a section nothing is saved.
struct Entry {
    const char* id;
    const char* tab;
    Kind kind;
    const char* section = nullptr;
    const char* key = nullptr;
    int def = 0;   // default: Toggle 0/1, Choice index, Number value, Key key code
    int min = 0;   // Number
    int max = 1;   // Number; Choice: number of names minus one
    int step = 1;  // Number
    // Choice: names as in the ini, also the label keys. Toggle: optionally two words of the ini {off, on},
    // "off"/"on" is still what gets displayed.
    const char* const* names = nullptr;
    bool developer = false;  // only visible when the developer tabs are unlocked (set_developer)
};

// Ini of the game. Unknown keys must be kept when writing.
struct Store {
    std::function<std::optional<std::string>(const char* section, const char* key)> read;
    std::function<void(const char* section, const char* key, const std::string& value)> write;
};

struct Hooks {
    std::function<std::string(std::string_view id)> label;  // language; empty: id itself
    std::function<std::string(int vk)> key_name;            // key code to name; empty: number
    std::function<int(std::string_view name)> key_code;     // name to key code, -1 unknown
    std::function<void(const char* id)> act;                // Action row triggered
    // The player changed a value (nav, capture, commit), never on set and load.
    std::function<void(const char* id, int value)> changed;
    std::function<std::string(std::string_view id)> hint;  // line below the selected row; empty: none
};

struct Canvas {
    std::function<void(int x, int y, int w, int h, std::uint32_t argb)> fill;
    std::function<void(int x, int y, const std::string& text, std::uint32_t argb)> text;
    std::function<int(const std::string& text)> text_width;
    int char_h = 8;  // line height of the font in virtual pixels
};

enum class Nav { Up, Down, Left, Right, PrevTab, NextTab, Activate, Back };

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// Dimensions of the window in virtual pixels. It sits in the middle of area and is never larger than area.
struct Style {
    Rect area;        // area, e.g. only the playfield
    int width = 0;    // window width
    int line = 0;     // row height
    int pad = 0;      // padding and gap between tabs
    int value_x = 0;  // value column from the left window edge; 0: values right-aligned
};

// What draw draws and hit matches. The height follows the tallest tab.
struct Layout {
    Rect window;
    std::vector<Rect> tabs;  // per visible tab, on several lines if space runs short
    std::vector<Rect> rows;  // per row of the selected tab, across the window width
    Rect hint;               // only with Hooks::hint, otherwise empty
};

struct Hit {
    enum class Area { Outside, Window, Tab, Row };
    Area area = Area::Outside;
    int index = -1;  // tab or row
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

    // In background mode and in the autopilot false: the menu then never opens.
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
    // first_tab: start on the first tab instead of where the menu was closed.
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

    // Locked rows are grey, are skipped and cannot be changed.
    void set_enabled(const char* id, bool on) {
        const Entry* before = current();
        if (const int i = find(id); i >= 0) enabled_[static_cast<std::size_t>(i)] = on;
        reclamp(before);
    }
    bool enabled(const Entry& e) const { return enabled_[index(e)]; }

    // Selects tab and row (mouse). false if the tab does not exist or the row is missing or locked; with a
    // valid tab its first free row is then selected, provided the tab changed.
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

    // Type a number on the selected row: digits (and '-' with a negative minimum), then commit or Activate.
    // Back discards. true if the character was consumed.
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
        const long long v = std::clamp<long long>(std::stoll(t), e->min, e->max);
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

    // Next key after Activate on a Key row; true if it was consumed.
    bool capture(int vk) {
        if (!capturing_) return false;
        capturing_ = false;
        if (const Entry* e = current(); e && enabled(*e)) change(*e, vk);
        return true;
    }

    // Values from the ini; missing or invalid values count as the default.
    void load(const Store& s) {
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const Entry& e = entries_[i];
            if (!e.section || !e.key) continue;
            const std::optional<std::string> v = s.read(e.section, e.key);
            values_[i] = v ? parse(e, *v) : e.def;
            dirty_[i] = false;
        }
    }
    // Only writes what changed since load (without load: since the default): a value of the ini that the menu cannot
    // represent stays as it is.
    void save(const Store& s) const {
        for (std::size_t i = 0; i < entries_.size(); ++i)
            if (dirty_[i] && entries_[i].section && entries_[i].key)
                s.write(entries_[i].section, entries_[i].key, text(entries_[i], values_[i]));
    }

    // Display of the value of a row (label via Hooks::label).
    std::string shown(const Entry& e) const {
        const int v = values_[index(e)];
        switch (e.kind) {
            case Kind::Toggle:
                return label(v ? "on" : "off");
            case Kind::Choice:
                return e.names ? label(e.names[std::clamp(v, 0, e.max)]) : std::to_string(v);
            case Kind::Number:
                return !typed_.empty() && &e == current() ? typed_ + "_" : std::to_string(v);
            case Kind::Key:
                return capturing_ && &e == current() ? "..." : key_name(v);
            case Kind::Action:
                return {};
        }
        return {};
    }

    // Dimensions as before from one scale: window 160 * scale wide, row (char_h + 2) * scale high.
    static Style style(const Canvas& c, int w, int h, int scale = 1) {
        return Style{{0, 0, w, h}, 160 * scale, (c.char_h + 2) * scale, 4 * scale, 0};
    }

    // Rectangles from the same calculation as draw; needs only text_width of c. Closed: everything empty.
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
        // Tab lines, one blank line, the rows, optionally the hint.
        // ponytail: no scrolling; if the tallest tab does not fit into area, rows stick out.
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

    // Order of the calls: window area, tabs, label and value per row, hint.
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
        if (const Entry* e = current(); e && hooks_.hint)
            if (const std::string h = hooks_.hint(e->id); !h.empty())
                c.text(l.hint.x + s.pad, l.hint.y, h, 0xFF808080u);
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
    // Value by the player: like set, plus Hooks::changed.
    void change(const Entry& e, int v) {
        const int before = values_[index(e)];
        set(e.id, v);
        if (values_[index(e)] != before && hooks_.changed) hooks_.changed(e.id, values_[index(e)]);
    }
    // Move by rows on (wrapping around), locked ones skipped.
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
    // If the selection moves to another row here, number input and key capture are dropped.
    void reclamp(const Entry* before) {
        clamp();
        if (current() == before) return;
        capturing_ = false;
        typed_.clear();
    }
    bool visible(const Entry& e) const { return developer_ || !e.developer; }
    int find(const char* id) const {
        for (std::size_t i = 0; i < entries_.size(); ++i)
            if (std::string_view(entries_[i].id) == id) return static_cast<int>(i);
        return -1;
    }
    std::string label(std::string_view id) const { return hooks_.label ? hooks_.label(id) : std::string(id); }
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
                return std::clamp(v, 0, e.max);
            case Kind::Number:
                return std::clamp(v, e.min, e.max);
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
        } else if (e.kind == Kind::Choice) {  // wrap around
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
        if (e.kind == Kind::Choice && e.names) return e.names[std::clamp(v, 0, e.max)];
        if (e.kind == Kind::Toggle && e.names) return e.names[v ? 1 : 0];
        if (e.kind == Kind::Key) return key_name(v);
        return std::to_string(v);
    }
};

}  // namespace re::menu
