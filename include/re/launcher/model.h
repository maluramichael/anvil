// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The launcher as data: pages, groups and controls, one control per setting or start switch, with default, range,
// dependency and validation. No window, no file access. A game fills the model, a view draws it.
//
//   Control& c = model.add("video", Kind::Choice, "renderer", "Renderer");
//   c.with_choices({{"auto", "Automatic"}, {"d3d9", "Direct3D 9"}}).with_default("auto")
//    .stored("game", "display", "renderer").as_switch("-renderer");
#pragma once
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace re::launcher {

class Model;

enum class Kind {
    Check,
    Choice,  // value is one of choices, or free text if editable (a resolution list)
    Slider,  // a number with a range
    Number,
    Text,
    Path,
    Keys,  // key binding: names separated by `separator`
    List,  // list box: rows are the choices; the mod list is a List with id "mods"
    Button,
    Progress,  // value "0" to "1"
    Message,   // value is the text: hint, note, key overview
};

enum class PathKind { Folder, OpenFile, SaveFile };

struct Choice {
    std::string value;
    std::string label;
    std::string arg{};  // value of the switch if it differs from the stored value
};

struct IniRef {
    std::string ini;  // id of an IniSpec of the launcher
    std::string section;
    std::string key;
};

// A name the setting had in an older version, in the same file as the first IniRef. See Control::formerly.
struct FormerName {
    std::string section, key;
    std::string height_key{};                                      // a size in two keys: `key` is the width
    std::vector<std::pair<std::string, std::string>> value_map{};  // old value, new value
    double old_max = 0;                                            // above 0: a number from 0 to old_max
    bool size = false;                                             // "1280x720" or "1280,720"
};

enum class Form {
    Value,  // name value (no name: the value alone)
    Flag,   // Check: the arguments for on and off
    Each,   // name item, once per word of the value
    Raw,    // the value is a piece of command line ("More switches")
};

struct Switch {
    std::string name;
    Form form = Form::Value;
    std::vector<std::string> on, off;  // Flag
    std::string prefix;                // "@" for a list file
    std::string none;                  // value that passes nothing besides "" ("1x" for the game speed)
};

struct Control {
    std::string id;  // unique, the name in -set ID=VALUE
    std::string page, group, label, help;
    Kind kind = Kind::Check;
    std::string value, initial, loaded;
    std::string on = "1", off = "0";  // Check: the stored words
    std::vector<Choice> choices;
    bool editable = false;
    double min = 0, max = 0, step = 0;  // Slider, Number: a range if max > min
    bool whole = false;                 // no fraction
    PathKind path_kind = PathKind::Folder;
    std::string filter;           // "SNES ROM|*.sfc;*.smc"
    std::string separator = ",";  // Keys
    size_t max_keys = 0;          // Keys: 0 no limit
    bool mouse = false;           // Keys: also takes mouse buttons ("MouseLeft", "MouseRight", "MouseMiddle")
    bool chords = false;          // Keys: Shift and Ctrl wait for the key that comes with them (KeyInput::shift, ctrl)
    std::vector<std::string> key_names;  // Keys: allowed names, empty: any
    std::string key_set;                 // Keys: the same key in another set is no conflict (keys of a second player)
    size_t max_length = 0;               // Text: bytes, 0 no limit
    std::string forbidden;               // Text: characters that may not occur
    std::vector<IniRef> ini;             // where it is stored; further refs get the same value (hooks can differ)
    bool size_pair = false;              // "WxH" split into the two refs, see stored_size
    std::vector<FormerName> former;      // tried in this order if the file has no value under `ini`
    bool from_former = false;            // the value came from an older name: the next save moves it
    Switch arg;
    bool has_arg = false;
    bool read_only = false;
    bool long_running = false;  // Button: the view runs it on a worker thread and shows the progress
    std::string url;            // Button: opens this web page (not in unattended runs)

    std::function<std::string(const Model&, const std::string& value)> check;  // error text or ""
    std::function<std::string(const Model&)> disabled;                         // why it is greyed, "" if not
    std::function<bool(const Model&)> visible;
    std::function<bool(const Model&)> passes;  // false: the switch is left off the command line

    Control& with_default(const std::string& v);  // also sets value
    Control& with_choices(std::vector<Choice> c);
    Control& with_words(const std::string& on_word, const std::string& off_word);
    Control& with_range(double lo, double hi, double by = 1);
    Control& with_help(std::string text);
    Control& in_group(std::string name);
    Control& stored(std::string ini_id, std::string section, std::string key);
    // One "1920x1080" control for two keys; "0x0" means automatic.
    Control& stored_size(const std::string& ini_id, const std::string& section, const std::string& width_key,
                         const std::string& height_key);
    // The setting had another name: its value is read from there once, the next save writes the new name and removes
    // the old line. Several calls are tried in the order given. A value that is not in the map is taken as it is.
    Control& formerly(const std::string& section, const std::string& key,
                      std::vector<std::pair<std::string, std::string>> value_map = {});
    // A number from 0 to old_max, scaled to the maximum of this slider.
    Control& formerly_scaled(const std::string& section, const std::string& key, double old_max);
    // For a size: one old value "1280x720" or "1280,720", or two old keys.
    Control& formerly_joined(const std::string& section, const std::string& key);
    Control& formerly_pair(const std::string& section, const std::string& width_key, const std::string& height_key);
    Control& as_switch(std::string name, Form form = Form::Value);
    Control& as_flag(std::vector<std::string> on_args, std::vector<std::string> off_args = {});
    Control& with_check(std::function<std::string(const Model&, const std::string&)> fn);
    Control& disabled_when(std::function<std::string(const Model&)> fn);
    Control& shown_when(std::function<bool(const Model&)> fn);
    Control& passed_when(std::function<bool(const Model&)> fn);

    bool checked() const { return value == on; }
    bool changed() const { return value != loaded; }
    // The value as it goes to a file or a switch: trimmed, numbers with a point.
    std::string normalized() const;
    // What the value of an older name means for this control, nothing if it is no number or no size.
    std::optional<std::string> convert(const FormerName& old, const std::string& old_value) const;
};

struct Page {
    std::string id, title;
    bool developer = false;  // a view may hide or fold these away
};

struct Problem {
    std::string control, page, text;
};

// English text to translated text, "%1" and "%2" stand for the parts. A missing text stays English.
using Translate = std::function<std::string(const std::string&)>;
std::string fill(std::string text, const std::vector<std::string>& parts);

struct KeyConflict {
    std::string key, first, second;  // control ids
};

struct KeyBinding {
    std::vector<std::string> changed;  // control ids, all values updated before callbacks run
    std::string problem;               // English message if capture was refused
};

class Model {
public:
    bool exclusive_keys = true;  // applies to captures, leaving existing ini values intact

    Page& add_page(const std::string& id, const std::string& title, bool developer = false);
    // Page "" is the frame around the tabs (game folder). Declaration order is the order on screen and on the command
    // line. A second control with the same id replaces the first in place.
    Control& add(const std::string& page, Kind kind, const std::string& id, const std::string& label);
    void remove(const std::string& id);

    const std::vector<Page>& pages() const { return pages_; }
    std::vector<Page> visible_pages() const;  // pages with at least one visible control
    const std::deque<Control>& controls() const { return controls_; }
    std::deque<Control>& controls() { return controls_; }
    Control* find(const std::string& id);
    const Control* find(const std::string& id) const;
    std::string value(const std::string& id) const;  // "" if unknown
    bool checked(const std::string& id) const;

    // Sets a value, "1" and "0" work for every Check. false: unknown or read only.
    bool set(const std::string& id, const std::string& value);
    bool is_visible(const Control& c) const;
    std::string disabled_reason(const Control& c) const;

    std::string problem(const Control& c, const Translate& tr = {}) const;  // "" if the value is fine
    // Problems of the enabled, visible controls; stored_only leaves out what is never written to a file.
    std::vector<Problem> validate(bool stored_only, const Translate& tr = {}) const;
    std::vector<KeyConflict> key_conflicts() const;
    // Press a key in a slot. An empty name clears the slot.
    KeyBinding bind_key(const std::string& id, size_t slot, const std::string& name);

    // Arguments of all enabled controls with a switch, in declaration order.
    std::vector<std::string> arguments() const;

    bool dirty() const;                         // a stored value differs from what was loaded
    void commit();                              // the current values are now the loaded ones
    void reset(const std::string& page = "*");  // back to the defaults, "*": every page

    // For the test "every switch and every ini key has a control": the names and keys without one.
    std::vector<std::string> uncovered_switches(const std::vector<std::string>& names) const;
    std::vector<std::string> uncovered_keys(const std::string& ini,
                                            const std::vector<std::pair<std::string, std::string>>& section_keys) const;

private:
    std::vector<Page> pages_;
    std::deque<Control> controls_;  // deque: references from add() stay valid
};

// "1920x1080" (also with X, * or a space) into its parts: 320x200 to 16384, or 0x0 for automatic.
bool parse_size(const std::string& text, int* width, int* height);

// The names of a Keys value without empty ones and "None".
std::vector<std::string> key_list(const std::string& value, const std::string& separator);

}  // namespace re::launcher
