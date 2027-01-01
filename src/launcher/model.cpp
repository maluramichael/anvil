// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/launcher/model.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <utility>

#include "re/key_names.h"
#include "re/launcher/command.h"
#include "re/launcher/system.h"
#include "re/settings_keys.h"
#include "re/window_size.h"

namespace re::launcher {
namespace {

std::string translate(const Translate& tr, const std::string& text, const std::vector<std::string>& parts) {
    return fill(tr ? tr(text) : text, parts);
}

// "-12.5" with a point, without regard to the locale. false for anything else.
bool parse_number(const std::string& text, double* out, bool whole) {
    size_t i = text.size() && text[0] == '-' ? 1 : 0;
    bool digit = false, point = false;
    double value = 0, scale = 1;
    for (; i < text.size(); ++i) {
        const char c = text[i];
        if (c >= '0' && c <= '9') {
            digit = true;
            if (point) scale /= 10;
            value = point ? value + (c - '0') * scale : value * 10 + (c - '0');
        } else if (c == '.' && !point && !whole) {
            point = true;
        } else {
            return false;
        }
    }
    *out = text.size() && text[0] == '-' ? -value : value;
    return digit;
}

std::string number_text(double v) {
    std::string s = std::to_string(v);
    for (char& c : s)
        if (c == ',') c = '.';
    while (s.find('.') != std::string::npos && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

std::vector<std::string> words(const std::string& value) {
    std::vector<std::string> out;
    std::string item;
    for (const char c : value + " ") {
        if (c != ' ' && c != '\t' && c != ';') {
            item += c;
        } else if (!item.empty()) {
            out.push_back(item);
            item.clear();
        }
    }
    return out;
}

std::string key_identity(const std::string& name) {
    const int code = re::key_from_name(name);
    return code ? std::to_string(code) : lower(name);
}

// The first of keys that has none of the names, nullptr if all have one.
const std::string* unknown_key(const std::vector<std::string>& keys, const std::vector<std::string>& names) {
    for (const std::string& key : keys) {
        const std::string identity = key_identity(key);
        if (std::none_of(names.begin(), names.end(),
                         [&](const std::string& name) { return key_identity(name) == identity; }))
            return &key;
    }
    return nullptr;
}

}  // namespace

std::string fill(std::string text, const std::vector<std::string>& parts) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const size_t n = i + 1 < text.size() ? static_cast<size_t>(text[i + 1] - '1') : 9;
        if (text[i] == '%' && n < parts.size() && n < 9) {
            out += parts[n];
            ++i;
        } else {
            out += text[i];
        }
    }
    return out;
}

bool parse_size(const std::string& text, int* width, int* height) {
    const size_t at = text.find_first_of("xX* ");
    if (at == std::string::npos) return false;
    const size_t next = text.find_first_not_of("xX* ", at);
    double w = 0, h = 0;
    if (next == std::string::npos || !parse_number(trim(text.substr(0, at)), &w, true) ||
        !parse_number(trim(text.substr(next)), &h, true))
        return false;
    if (w < 0 || h < 0 || w > 16384 || h > 16384) return false;
    const WindowSize size{static_cast<int>(w), static_cast<int>(h)};
    if (!size.valid()) return false;
    *width = size.width;
    *height = size.height;
    return true;
}

std::vector<std::string> key_list(const std::string& value, const std::string& separator) {
    std::vector<std::string> out;
    size_t pos = 0;
    const bool blanks = separator.find_first_not_of(' ') == std::string::npos;
    while (pos <= value.size()) {
        size_t end = blanks ? value.find_first_of(" \t", pos) : value.find(separator, pos);
        if (end == std::string::npos) end = value.size();
        const std::string key = trim(value.substr(pos, end - pos));
        if (!key.empty() && !re::is_no_key(key)) out.push_back(key);
        pos = end + (blanks ? 1 : separator.size());
    }
    return out;
}

Control& Control::with_default(const std::string& v) {
    value = initial = loaded = v;
    return *this;
}
Control& Control::with_choices(std::vector<Choice> c) {
    choices = std::move(c);
    return *this;
}
Control& Control::with_words(const std::string& on_word, const std::string& off_word) {
    const bool was_on = value == on;
    on = on_word;
    off = off_word;
    return with_default(was_on ? on : off);
}
Control& Control::with_range(double lo, double hi, double by) {
    min = lo;
    max = hi;
    step = by;
    return *this;
}
Control& Control::with_help(std::string text) {
    help = std::move(text);
    return *this;
}
Control& Control::in_group(std::string name) {
    group = std::move(name);
    return *this;
}
Control& Control::stored(std::string ini_id, std::string section, std::string key) {
    ini.push_back({std::move(ini_id), std::move(section), std::move(key)});
    return *this;
}
Control& Control::stored_size(const std::string& ini_id, const std::string& section, const std::string& width_key,
                              const std::string& height_key) {
    ini = {{ini_id, section, width_key}, {ini_id, section, height_key}};
    size_pair = true;
    return *this;
}
Control& Control::formerly(const std::string& section, const std::string& key,
                           std::vector<std::pair<std::string, std::string>> value_map) {
    FormerName old{section, key};
    old.value_map = std::move(value_map);
    former.push_back(std::move(old));
    return *this;
}
Control& Control::formerly_scaled(const std::string& section, const std::string& key, double old_max) {
    FormerName old{section, key};
    old.old_max = old_max;
    former.push_back(std::move(old));
    return *this;
}
Control& Control::formerly_joined(const std::string& section, const std::string& key) {
    return formerly_pair(section, key, {});
}
Control& Control::formerly_pair(const std::string& section, const std::string& width_key,
                                const std::string& height_key) {
    FormerName old{section, width_key, height_key};
    old.size = true;
    former.push_back(std::move(old));
    return *this;
}
Control& Control::as_switch(std::string name, Form form) {
    arg = Switch{};
    arg.name = std::move(name);
    arg.form = form;
    if (form == Form::Flag) arg.on = {arg.name};
    has_arg = true;
    return *this;
}
Control& Control::as_flag(std::vector<std::string> on_args, std::vector<std::string> off_args) {
    arg = Switch{};
    arg.name = on_args.empty() ? std::string() : on_args[0];
    arg.form = Form::Flag;
    arg.on = std::move(on_args);
    arg.off = std::move(off_args);
    has_arg = true;
    return *this;
}
Control& Control::with_check(std::function<std::string(const Model&, const std::string&)> fn) {
    check = std::move(fn);
    return *this;
}
Control& Control::disabled_when(std::function<std::string(const Model&)> fn) {
    disabled = std::move(fn);
    return *this;
}
Control& Control::shown_when(std::function<bool(const Model&)> fn) {
    visible = std::move(fn);
    return *this;
}
Control& Control::passed_when(std::function<bool(const Model&)> fn) {
    passes = std::move(fn);
    return *this;
}

std::string Control::normalized() const {
    if (kind == Kind::Check || (kind == Kind::Choice && !editable)) return value;
    std::string v = trim(value);
    if (kind == Kind::Number || kind == Kind::Slider) std::replace(v.begin(), v.end(), ',', '.');
    return v;
}

std::optional<std::string> Control::convert(const FormerName& old, const std::string& old_value) const {
    std::string v = trim(old_value);
    if (old.size) {
        std::replace(v.begin(), v.end(), ',', 'x');
        int width = 0, height = 0;
        if (!parse_size(v, &width, &height)) return std::nullopt;
        return std::to_string(width) + "x" + std::to_string(height);
    }
    if (old.old_max > 0) {
        std::replace(v.begin(), v.end(), ',', '.');
        double n = 0;
        if (!parse_number(v, &n, false)) return std::nullopt;
        // Whole numbers, except for a slider that itself moves in smaller steps.
        const double unit = !whole && step > 0 && step < 1 ? step : 1;
        n = std::round(n * max / old.old_max / unit) * unit;
        return number_text(std::min(std::max(n, min), max));
    }
    for (const auto& pair : old.value_map)
        if (iequals(pair.first, v)) return pair.second;
    return old_value;
}

Page& Model::add_page(const std::string& id, const std::string& title, bool developer) {
    for (Page& p : pages_)
        if (p.id == id) return p;
    pages_.push_back({id, title, developer});
    return pages_.back();
}

Control& Model::add(const std::string& page, Kind kind, const std::string& id, const std::string& label) {
    Control c;
    c.page = page;
    c.kind = kind;
    c.id = id;
    c.label = label;
    if (kind == Kind::Check) c.with_default(c.off);
    if (Control* old = find(id)) {
        *old = c;
        return *old;
    }
    controls_.push_back(std::move(c));
    return controls_.back();
}

void Model::remove(const std::string& id) {
    for (auto it = controls_.begin(); it != controls_.end(); ++it) {
        if (it->id != id) continue;
        controls_.erase(it);  // invalidates references: only during declare()
        return;
    }
}

std::vector<Page> Model::visible_pages() const {
    std::vector<Page> out;
    for (const Page& p : pages_)
        for (const Control& c : controls_)
            if (c.page == p.id && is_visible(c)) {
                out.push_back(p);
                break;
            }
    return out;
}

const Control* Model::find(const std::string& id) const {
    for (const Control& c : controls_)
        if (iequals(c.id, id)) return &c;
    return nullptr;
}

Control* Model::find(const std::string& id) {
    for (Control& c : controls_)
        if (iequals(c.id, id)) return &c;
    return nullptr;
}

std::string Model::value(const std::string& id) const {
    const Control* c = find(id);
    return c ? c->value : std::string();
}

bool Model::checked(const std::string& id) const {
    const Control* c = find(id);
    return c && c->checked();
}

bool Model::set(const std::string& id, const std::string& value) {
    Control* c = find(id);
    if (!c || c->read_only) return false;
    std::string v = value;
    if (c->kind == Kind::Check && (v == "1" || v == "0")) v = v == "1" ? c->on : c->off;
    if (c->kind == Kind::Choice)
        for (const Choice& choice : c->choices)
            if (iequals(choice.value, v)) v = choice.value;
    c->value = v;
    return true;
}

bool Model::is_visible(const Control& c) const {
    return !c.visible || c.visible(*this);
}

std::string Model::disabled_reason(const Control& c) const {
    return c.disabled ? c.disabled(*this) : std::string();
}

std::string Model::problem(const Control& c, const Translate& tr) const {
    if (c.kind == Kind::Message) return {};  // a text on the page, several lines are fine
    const std::string v = c.normalized();
    const std::string label = tr ? tr(c.label) : c.label;
    const auto wrong = [&](const std::string& text, const std::string& more = std::string()) {
        return translate(tr, text, {label, v, more});
    };
    if (v.find_first_of(std::string("\r\n\0", 3)) != std::string::npos)
        return wrong("%1: line breaks are not allowed.");
    switch (c.kind) {
        case Kind::Number:
        case Kind::Slider: {
            if (v.empty() && c.initial.empty()) break;  // not set
            double n = 0;
            if (!parse_number(v, &n, c.whole)) return wrong("%1: \"%2\" is not a number.");
            if (c.max > c.min && (n < c.min || n > c.max))
                return wrong("%1: \"%2\" is out of range (%3).", number_text(c.min) + " - " + number_text(c.max));
            break;
        }
        case Kind::Choice: {
            // A value the file already had stays: the launcher must not lose what it does not know.
            if (c.editable || c.choices.empty() || v == c.loaded) break;
            for (const Choice& choice : c.choices)
                if (choice.value == v) return c.check ? c.check(*this, v) : std::string();
            return wrong("%1: \"%2\" is not one of the choices.");
        }
        case Kind::Text:
            if (c.max_length && v.size() > c.max_length) return wrong("%1: too long.");
            if (v.find_first_of(c.forbidden) != std::string::npos)
                return wrong("%1: these characters are not allowed: %3", c.forbidden);
            break;
        case Kind::Path:
            if (v.find('"') != std::string::npos) return wrong("%1: quotation marks are not allowed.");
            break;
        case Kind::Keys: {
            const std::vector<std::string> keys = key_list(v, c.separator);
            if (c.max_keys && keys.size() > c.max_keys)
                return wrong("%1: at most %3 keys.", std::to_string(c.max_keys));
            if (c.key_names.empty()) break;
            if (const std::string* key = unknown_key(keys, c.key_names))
                return wrong("%1: no key is called \"%3\".", *key);
            break;
        }
        default:
            break;
    }
    int width = 0, height = 0;
    if (c.size_pair && !v.empty() && !parse_size(v, &width, &height))
        return wrong("%1: \"%2\" is not a size (width x height).");
    return c.check ? c.check(*this, v) : std::string();
}

std::vector<Problem> Model::validate(bool stored_only, const Translate& tr) const {
    std::vector<Problem> out;
    for (const Control& c : controls_) {
        if ((stored_only && c.ini.empty()) || !is_visible(c) || !disabled_reason(c).empty()) continue;
        const std::string text = problem(c, tr);
        if (!text.empty()) out.push_back({c.id, c.page, text});
    }
    return out;
}

std::vector<KeyConflict> Model::key_conflicts() const {
    std::vector<KeyConflict> out;
    std::map<std::pair<std::string, std::string>, std::string> owner;  // key set and key, control id
    for (const Control& c : controls_) {
        if (c.kind != Kind::Keys) continue;
        for (const std::string& key : key_list(c.value, c.separator)) {
            const auto added = owner.emplace(std::pair(c.key_set, key_identity(key)), c.id);
            if (!added.second && added.first->second != c.id) out.push_back({key, added.first->second, c.id});
        }
    }
    return out;
}

KeyBinding Model::bind_key(const std::string& id, size_t slot, const std::string& name) {
    Control* target = find(id);
    if (!target || target->kind != Kind::Keys || target->read_only || !disabled_reason(*target).empty()) return {};
    if (re::is_no_key(name)) return {{}, "This key cannot be used."};
    const bool menu = id == settings::kMenuKeyKey;
    const std::string identity = key_identity(name);
    const auto matches = [&](const std::string& key) { return key_identity(key) == identity; };
    if (menu && name.empty()) return {{}, "Menu key is reserved."};
    if (!menu && !name.empty()) {
        const Control* reserved = find(settings::kMenuKeyKey);
        if (reserved) {
            const auto keys = key_list(reserved->value, reserved->separator);
            if (std::any_of(keys.begin(), keys.end(), matches)) return {{}, "Menu key is reserved."};
        }
    }

    // Prepare all changes before writing any. A locked owner can veto the whole capture.
    std::vector<std::pair<Control*, std::string>> changes;
    const auto update = [&](Control& c, const std::vector<std::string>& keys) {
        std::string value;
        for (const std::string& key : keys) value += (value.empty() ? "" : c.separator) + key;
        if (value.empty()) value = re::kNoKey;
        if (value != c.value) changes.emplace_back(&c, std::move(value));
    };
    if (!name.empty() && (exclusive_keys || menu)) {
        for (Control& other : controls_) {
            if (&other == target || other.kind != Kind::Keys || (!menu && other.key_set != target->key_set)) continue;
            auto keys = key_list(other.value, other.separator);
            const auto end = std::remove_if(keys.begin(), keys.end(), matches);
            if (end == keys.end()) continue;
            if (other.read_only) return {{}, "This key is locked."};
            keys.erase(end, keys.end());
            update(other, keys);
        }
    }

    auto keys = key_list(target->value, target->separator);
    if (name.empty()) {
        if (slot >= keys.size()) return {};
        keys.erase(keys.begin() + slot);
    } else {
        const auto bound = std::find_if(keys.begin(), keys.end(), matches);
        if (bound == keys.end()) {
            const std::string stored = name == "," && target->separator == "," ? "Comma" : name;
            if (slot < keys.size())
                keys[slot] = stored;
            else
                keys.push_back(stored);
        } else if (changes.empty() && !menu) {
            keys.erase(std::remove_if(bound, keys.end(), matches), keys.end());
        }
    }
    update(*target, keys);

    KeyBinding result;
    for (auto& change : changes) {
        result.changed.push_back(change.first->id);
        change.first->value = std::move(change.second);
    }
    return result;
}

std::vector<std::string> Model::arguments() const {
    std::vector<std::string> out;
    for (const Control& c : controls_) {
        if (!c.has_arg || !disabled_reason(c).empty() || (c.passes && !c.passes(*this))) continue;
        const Switch& s = c.arg;
        std::string v = c.normalized();
        switch (s.form) {
            case Form::Flag: {
                const std::vector<std::string>& add = c.checked() ? s.on : s.off;
                out.insert(out.end(), add.begin(), add.end());
                break;
            }
            case Form::Each:
                for (const std::string& item : words(v)) {
                    if (!s.name.empty()) out.push_back(s.name);
                    out.push_back(s.prefix + item);
                }
                break;
            case Form::Raw:
                for (std::string& item : split_command_line(v)) out.push_back(std::move(item));
                break;
            case Form::Value: {
                if (v.empty() || v == s.none) break;
                for (const Choice& choice : c.choices)
                    if (choice.value == v && !choice.arg.empty()) {
                        v = choice.arg;
                        break;
                    }
                if (!s.name.empty()) out.push_back(s.name);
                out.push_back(s.prefix + v);
                break;
            }
        }
    }
    return out;
}

bool Model::dirty() const {
    for (const Control& c : controls_)
        if (!c.ini.empty() && c.changed()) return true;
    return false;
}

void Model::commit() {
    for (Control& c : controls_) c.loaded = c.value;
}

void Model::reset(const std::string& page) {
    for (Control& c : controls_)
        if (!c.read_only && c.id != "game_dir" && (page == "*" || c.page == page)) c.value = c.initial;
}

std::vector<std::string> Model::uncovered_switches(const std::vector<std::string>& names) const {
    std::vector<std::string> out;
    for (const std::string& name : names) {
        bool found = false;
        for (const Control& c : controls_) {
            if (!c.has_arg) continue;
            found = found || c.arg.name == name;
            for (const auto* list : {&c.arg.on, &c.arg.off})
                found = found || std::find(list->begin(), list->end(), name) != list->end();
        }
        if (!found) out.push_back(name);
    }
    return out;
}

std::vector<std::string> Model::uncovered_keys(
    const std::string& ini, const std::vector<std::pair<std::string, std::string>>& section_keys) const {
    std::vector<std::string> out;
    for (const auto& want : section_keys) {
        bool found = false;
        for (const Control& c : controls_)
            for (const IniRef& ref : c.ini)
                found = found || (ref.ini == ini && iequals(ref.section, want.first) && iequals(ref.key, want.second));
        if (!found) out.push_back(want.first + "." + want.second);
    }
    return out;
}

}  // namespace re::launcher
