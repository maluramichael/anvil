// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Internal menu of all game rebuilds. Layout, navigation and values as
// data, saving through an ini interface of the game, drawing only through callbacks (rectangle, text) in virtual
// pixels with one scale. No game logic, no window functions: every game supplies its entries,
// labels (language), key names and the ini.
//
// Kind::KeyList is a row with several keys (keys, set_keys). Capturing adds the pressed key, or removes it if the list
// has it already; meanwhile the hint line says so (label "key_list_hint"). Hooks::changed gets the number of keys. In
// the ini it is the text of re::key_list_text (re/key_names.h, link anvil::core), not Hooks::key_name and key_code.
// A missing or unreadable value counts as the one key def (0: none); a game with several default keys returns them from
// Store::read. "none" and legacy empty values are empty lists.
// A row with Entry::file goes through Store::read_file and write_file, if the store has them.
#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "re/key_names.h"
#include "re/settings_keys.h"
#include "re/vk.h"
#include "re/window_size.h"

namespace re::menu {

enum class Kind { Toggle, Choice, Number, Key, Action, KeyList, WindowSize };

// One row. id is also the key for the label (Hooks::label). Without a section nothing is saved.
struct Entry {
    const char* id;
    const char* tab;
    Kind kind;
    const char* section = nullptr;
    const char* key = nullptr;
    int def = 0;   // default: Toggle 0/1, Choice index, Number value, Key and KeyList key code
    int min = 0;   // Number
    int max = 1;   // Number; Choice: number of names minus one
    int step = 1;  // Number
    // Choice: names as in the ini, also the label keys. Toggle: optionally two words of the ini {off, on},
    // "off"/"on" is still what gets displayed.
    const char* const* names = nullptr;
    bool developer = false;         // only visible when the developer tabs are unlocked (set_developer)
    const char* file = nullptr;     // name the game gives one of its ini files; nullptr: the usual one
    std::string_view key_set = {};  // independent bindings, for example those of player two
    const char* title = nullptr;    // default label for a shared row
    const char* help = nullptr;     // default hint, up to two lines
    bool wrap = false;              // Number: one step past an end goes to the other end
};

// Ini of the game. Unknown keys must be kept when writing.
struct Store {
    std::function<std::optional<std::string>(const char* section, const char* key)> read;
    std::function<void(const char* section, const char* key, const std::string& value)> write;
    // Optional, for rows with Entry::file. Left empty, those rows use read and write too.
    std::function<std::optional<std::string>(const char* file, const char* section, const char* key)> read_file = {};
    std::function<void(const char* file, const char* section, const char* key, const std::string& value)> write_file =
        {};
};

struct Hooks {
    std::function<std::string(std::string_view id)> label;  // language; empty: id itself
    std::function<std::string(int vk)> key_name;            // key code to name; empty: number
    std::function<int(std::string_view name)> key_code;     // name to key code, -1 unknown
    std::function<void(const char* id)> act;                // Action row triggered
    // The player changed a value (nav, capture, commit), never on set and load.
    std::function<void(const char* id, int value)> changed;
    std::function<std::string(std::string_view id)> hint;  // line below the selected row; empty: none
    // Return false to keep the previous choice and show why. Fullscreen may defer a change to windowed mode.
    std::function<bool(re::WindowSize)> apply_window_size = {};
    std::function<bool()> window_size_unavailable = {};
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
    int right() const { return x + w; }   // first column outside
    int bottom() const { return y + h; }  // first line outside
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
    int index = -1;           // tab or row
    bool right_half = false;  // the pointer is in the right half of a row (for "less" and "more" on one row)
};

inline Hit hit(const Layout& l, int x, int y) {
    if (!l.window.contains(x, y)) return {};
    for (std::size_t i = 0; i < l.tabs.size(); ++i)
        if (l.tabs[i].contains(x, y)) return {Hit::Area::Tab, static_cast<int>(i)};
    for (std::size_t i = 0; i < l.rows.size(); ++i)
        if (l.rows[i].contains(x, y)) return {Hit::Area::Row, static_cast<int>(i), x >= l.rows[i].x + l.rows[i].w / 2};
    return {Hit::Area::Window, -1};
}

// One line per row, for logs and tests: "row 0: x=200 y=44 w=200 h=12".
inline std::string describe(const Layout& l) {
    std::string out;
    for (std::size_t i = 0; i < l.rows.size(); ++i) {
        const Rect& r = l.rows[i];
        out += "row " + std::to_string(i) + ": x=" + std::to_string(r.x) + " y=" + std::to_string(r.y) +
               " w=" + std::to_string(r.w) + " h=" + std::to_string(r.h) + "\n";
    }
    return out;
}

class Menu {
public:
    Menu(std::vector<Entry> entries, Hooks hooks) : entries_(std::move(entries)), hooks_(std::move(hooks)) {
        for (const Entry& e : entries_) {
            values_.push_back(e.kind == Kind::KeyList ? 0 : e.def);
            lists_.push_back(default_keys(e));
        }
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

    // Games that deliberately share keys can allow this for future captures.
    void set_exclusive_keys(bool on) { exclusive_keys_ = on; }

    bool is_open() const { return open_; }
    // first_tab: start on the first tab instead of where the menu was closed.
    void open(bool first_tab = false) {
        open_ = allowed_;
        if (first_tab) tab_ = row_ = 0;
        clamp();
    }
    void close() {
        open_ = capturing_ = false;
        capture_hint_ = nullptr;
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
        const Kind kind = entries_[static_cast<std::size_t>(i)].kind;
        if (kind == Kind::KeyList || kind == Kind::WindowSize) return;
        const auto n = static_cast<std::size_t>(i);
        const int fitted = fit(entries_[n], v);
        dirty_[n] = dirty_[n] || fitted != values_[n];
        values_[n] = fitted;
    }

    re::WindowSize window_size() const {
        const int i = find(settings::kWindowSizeId);
        if (i < 0 || entries_[static_cast<std::size_t>(i)].kind != Kind::WindowSize) return {};
        const int choice = values_[static_cast<std::size_t>(i)];
        return choice == kWindowSizeCount ? custom_window_size_ : kWindowSizes[choice];
    }

    // Synchronize a change made outside the menu, such as a drag on the native window frame.
    void set_window_size(re::WindowSize size) {
        const int i = find(settings::kWindowSizeId);
        if (i < 0 || entries_[static_cast<std::size_t>(i)].kind != Kind::WindowSize || !size.valid()) return;
        const auto n = static_cast<std::size_t>(i);
        const int choice = window_size_index(size);
        dirty_[n] = dirty_[n] || window_size() != size;
        if (choice == kWindowSizeCount) custom_window_size_ = size;
        values_[n] = choice;
        rejected_size_choice_.reset();
    }

    // The keys of a KeyList row; empty for another id.
    std::vector<int> keys(const char* id) const {
        const int i = find(id);
        return i < 0 ? std::vector<int>{} : lists_[static_cast<std::size_t>(i)];
    }
    void set_keys(const char* id, std::vector<int> keys) {
        const int i = find(id);
        if (i < 0 || entries_[static_cast<std::size_t>(i)].kind != Kind::KeyList) return;
        const auto n = static_cast<std::size_t>(i);
        dirty_[n] = dirty_[n] || keys != lists_[n];
        lists_[n] = std::move(keys);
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
            capture_hint_ = nullptr;
            typed_.clear();
            skip_disabled();
        }
        const std::vector<const Entry*> r = rows();
        if (row < 0 || row >= static_cast<int>(r.size()) || !enabled(*r[static_cast<std::size_t>(row)])) return false;
        if (row != row_) {
            row_ = row;
            capturing_ = false;
            capture_hint_ = nullptr;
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
        capture_hint_ = nullptr;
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
        if (vk == re::kVkEscape) return true;
        if (const Entry* e = current(); e && enabled(*e) && vk > 0) capture_key(*e, vk);
        return true;
    }

    // Values from the ini; missing or invalid values count as the default.
    void load(const Store& s) {
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const Entry& e = entries_[i];
            if (!e.section || !e.key) continue;
            const auto read = [&](const char* key) {
                return e.file && s.read_file ? s.read_file(e.file, e.section, key) : s.read(e.section, key);
            };
            const auto v = read(e.key);
            if (e.kind == Kind::WindowSize) {
                const re::WindowSize size{size_dimension(v), size_dimension(read(settings::kHeightKey))};
                custom_window_size_ = {};
                set_window_size(size.valid() ? size : re::WindowSize{});
            } else if (e.kind == Kind::KeyList)
                lists_[i] = v ? parse_keys(e, *v) : default_keys(e);
            else
                values_[i] = v ? parse(e, *v) : e.def;
            dirty_[i] = false;
        }
    }
    // Only writes what changed since load (without load: since the default): a value of the ini that the menu cannot
    // represent stays as it is.
    void save(const Store& s) const {
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const Entry& e = entries_[i];
            if (!dirty_[i] || !e.section || !e.key) continue;
            const auto write = [&](const char* key, const std::string& value) {
                if (e.file && s.write_file)
                    s.write_file(e.file, e.section, key, value);
                else
                    s.write(e.section, key, value);
            };
            if (e.kind == Kind::WindowSize) {
                const auto size = window_size();
                write(e.key, std::to_string(size.width));
                write(settings::kHeightKey, std::to_string(size.height));
            } else {
                write(e.key, e.kind == Kind::KeyList ? re::key_list_text(lists_[i]) : text(e, values_[i]));
            }
        }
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
                return capturing_ && &e == current() ? "..." : v == 0 ? label(kNoKey) : key_name(v);
            case Kind::Action:
                return {};
            case Kind::WindowSize: {
                const auto size = window_size();
                return size.automatic() ? label("Automatic") : window_size_text(size, " x ");
            }
            case Kind::KeyList:
                return capturing_ && &e == current() ? "..." : key_names_shown(lists_[index(e)]);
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
        int hint_lines = hooks_.hint ? 1 : 0;
        for (const Entry& e : entries_) {
            if (!visible(e)) continue;
            if (is_key_entry(e)) hint_lines = std::max(hint_lines, e.kind == Kind::KeyList ? 2 : 1);
            if (e.help) {
                const bool multiline = std::string_view(e.help).find('\n') != std::string_view::npos;
                hint_lines = std::max(hint_lines, multiline ? 2 : 1);
            }
        }
        // Tab lines, one blank line, the rows, optionally the hint.
        // ponytail: no scrolling; if the tallest tab does not fit into area, rows stick out.
        const int rows_top = (tab_line + 2) * s.line;
        const int lines = tab_line + 2 + static_cast<int>(most) + hint_lines;
        const int h = std::min(s.area.h, s.line * lines + s.pad * 2);
        l.window = {s.area.x + (s.area.w - w) / 2, s.area.y + (s.area.h - h) / 2, w, h};
        const int top = l.window.y + s.pad;
        for (Rect& r : l.tabs) r.x += l.window.x, r.y += top;
        const std::size_t count = rows().size();
        for (std::size_t i = 0; i < count; ++i)
            l.rows.push_back({l.window.x, top + rows_top + s.line * static_cast<int>(i), w, s.line});
        if (hint_lines) l.hint = {l.window.x, top + rows_top + s.line * static_cast<int>(most), w, s.line * hint_lines};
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
            const Entry& entry = *r[i];
            const std::string title = label(entry.id);
            c.text(l.window.x + s.pad, y, entry.title && title == entry.id ? entry.title : title, color);
            const std::string v = shown(*r[i]);
            const int vx = s.value_x ? s.value_x : l.window.w - s.pad - c.text_width(v);
            c.text(l.window.x + vx, y, v, color);
        }
        if (const Entry* e = current()) {
            const std::string h = hint_of(*e);
            if (h.empty()) return;
            const std::size_t next = h.find('\n');
            c.text(l.hint.x + s.pad, l.hint.y, h.substr(0, next), 0xFF808080u);
            if (next != std::string::npos && l.hint.h >= 2 * s.line)
                c.text(l.hint.x + s.pad, l.hint.y + s.line, h.substr(next + 1), 0xFF808080u);
        }
    }
    void draw(const Canvas& c, int w, int h, int scale = 1) const { draw(c, style(c, w, h, scale)); }

private:
    std::vector<Entry> entries_;
    Hooks hooks_;
    std::vector<int> values_;
    re::WindowSize custom_window_size_{};
    std::optional<int> rejected_size_choice_;
    std::vector<std::vector<int>> lists_;  // keys of the KeyList rows, per entry like values_
    std::vector<bool> dirty_, enabled_;
    std::string typed_;
    const char* capture_hint_ = nullptr;
    bool exclusive_keys_ = true;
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
    static bool is_key_entry(const Entry& e) { return e.kind == Kind::Key || e.kind == Kind::KeyList; }
    static bool is_menu_key(const Entry& e) { return std::string_view(e.id) == settings::kMenuKeyKey; }

    bool has_key(const Entry& e, int vk) const {
        if (e.kind == Kind::Key) return values_[index(e)] == vk;
        const auto& keys = lists_[index(e)];
        return e.kind == Kind::KeyList && std::find(keys.begin(), keys.end(), vk) != keys.end();
    }

    bool shares_keys(const Entry& e, const Entry& other) const {
        return &e != &other && (e.key_set == other.key_set || is_menu_key(e) || is_menu_key(other));
    }

    void capture_key(const Entry& e, int vk) {
        std::vector<const Entry*> owners;
        for (const Entry& other : entries_) {
            if (!shares_keys(e, other) || !has_key(other, vk)) continue;
            if (is_menu_key(other)) {
                capture_hint_ = "Menu key is reserved.";
                return;
            }
            if (!exclusive_keys_ && !is_menu_key(e)) continue;
            if (!enabled(other)) {
                capture_hint_ = "This key is locked.";
                return;
            }
            owners.push_back(&other);
        }
        for (const Entry* other : owners) {
            if (other->kind == Kind::KeyList) {
                auto keys = lists_[index(*other)];
                keys.erase(std::remove(keys.begin(), keys.end(), vk), keys.end());
                set_keys(other->id, std::move(keys));
            } else {
                set(other->id, 0);
            }
        }
        const bool changed = e.kind == Kind::KeyList || !has_key(e, vk);
        if (e.kind == Kind::KeyList) {
            auto keys = lists_[index(e)];
            const auto first = std::find(keys.begin(), keys.end(), vk);
            if (first == keys.end()) {
                keys.push_back(vk);
            } else {
                const auto keep = owners.empty() ? first : first + 1;
                keys.erase(std::remove(keep, keys.end(), vk), keys.end());
            }
            set_keys(e.id, std::move(keys));
        } else {
            set(e.id, vk);
        }
        if (hooks_.changed) {
            for (const Entry* other : owners) notify_key_change(*other);
            if (changed) notify_key_change(e);
        }
    }

    void notify_key_change(const Entry& e) const {
        hooks_.changed(e.id, e.kind == Kind::KeyList ? static_cast<int>(lists_[index(e)].size()) : value(e.id));
    }

    static std::vector<int> default_keys(const Entry& e) {
        return e.kind == Kind::KeyList && e.def > 0 ? std::vector<int>{e.def} : std::vector<int>{};
    }
    static std::vector<int> parse_keys(const Entry& e, const std::string& s) {
        std::vector<int> keys = re::keys_from_list(s);
        return keys.empty() && !s.empty() && !re::is_no_key(s) ? default_keys(e) : keys;
    }
    std::string key_names_shown(const std::vector<int>& keys) const {
        if (keys.empty()) return label(kNoKey);
        if (!hooks_.key_name) return re::key_list_text(keys);
        std::string out;
        for (const int vk : keys) out += (out.empty() ? "" : ",") + hooks_.key_name(vk);
        return out;
    }
    bool has_key_conflict(const Entry& e) const {
        if (!is_key_entry(e)) return false;
        const auto conflicts = [&](int vk) {
            return vk > 0 && std::any_of(entries_.begin(), entries_.end(), [&](const Entry& other) {
                       return shares_keys(e, other) && has_key(other, vk);
                   });
        };
        if (e.kind == Kind::Key) return conflicts(value(e.id));
        const auto& keys = lists_[index(e)];
        return std::any_of(keys.begin(), keys.end(), conflicts);
    }

    std::string hint_of(const Entry& e) const {
        if (capture_hint_) return label(capture_hint_);
        if (e.kind == Kind::WindowSize &&
            (rejected_size_choice_ || (hooks_.window_size_unavailable && hooks_.window_size_unavailable())))
            return label(kWindowSizeDoesNotFit);
        if (capturing_ && e.kind == Kind::KeyList) {
            const std::string h = label("key_list_hint");
            return h == "key_list_hint" ? "Same key removes\nEsc cancels" : h;
        }
        if (has_key_conflict(e)) return label("Key also bound to another action.");
        const std::string hint = hooks_.hint ? hooks_.hint(e.id) : std::string();
        return hint.empty() && e.help ? e.help : hint;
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
        capture_hint_ = nullptr;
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
    static int size_dimension(const std::optional<std::string>& text) {
        if (!text) return 0;
        try {
            std::size_t used = 0;
            const int dimension = std::stoi(*text, &used);
            return used == text->size() ? dimension : -1;
        } catch (...) {
            return -1;
        }
    }
    static int window_size_index(re::WindowSize size) {
        for (int i = 0; i < kWindowSizeCount; ++i)
            if (size == kWindowSizes[i]) return i;
        return kWindowSizeCount;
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
        } else if (e.kind == Kind::Key || e.kind == Kind::KeyList) {
            capturing_ = activate;
        } else if (e.kind == Kind::Toggle) {
            change(e, value(e.id) ? 0 : 1);
        } else if (e.kind == Kind::WindowSize) {
            const int count = kWindowSizeCount + !custom_window_size_.automatic();
            const int from = rejected_size_choice_.value_or(value(e.id));
            const int next = (from + dir + count) % count;
            const re::WindowSize size = next == kWindowSizeCount ? custom_window_size_ : kWindowSizes[next];
            if (hooks_.apply_window_size && !hooks_.apply_window_size(size)) {
                rejected_size_choice_ = next;
            } else {
                const bool changed = size != window_size();
                set_window_size(size);
                if (changed && hooks_.changed) hooks_.changed(e.id, next);
            }
        } else if (e.kind == Kind::Choice) {  // wrap around
            change(e, (value(e.id) + dir + e.max + 1) % (e.max + 1));
        } else {
            int next = value(e.id) + dir * e.step;
            if (e.wrap && next > e.max) next = e.min;
            if (e.wrap && next < e.min) next = e.max;
            change(e, next);
        }
    }
    int parse(const Entry& e, const std::string& s) const {
        if (e.kind == Kind::Choice && e.names) {
            for (int i = 0; i <= e.max; ++i)
                if (s == e.names[i]) return i;
            return e.def;
        }
        if (e.kind == Kind::Key) {
            if (re::is_no_key(s) && !is_menu_key(e)) return 0;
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
        if (e.kind == Kind::Key) return v == 0 ? kNoKey : key_name(v);
        return std::to_string(v);
    }
};

}  // namespace re::menu
