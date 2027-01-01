// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/launcher/launcher.h"
#include "re/match_report.h"

#include <algorithm>

#include "re/clock.h"
#include "re/launcher/command.h"
#include "re/log.h"
#include "re/settings_keys.h"

namespace re::launcher {
namespace {

#ifdef _WIN32
constexpr const char* kExe = ".exe";
#else
constexpr const char* kExe = "";
#endif

constexpr int kBackgroundTimeoutMs = 5 * 60 * 1000;

bool all_digits(const std::string& s) {
    return !s.empty() && s.size() < 7 && s.find_first_not_of("0123456789") == std::string::npos;
}

// args[at...] starts with exactly these words.
bool matches(const std::vector<std::string>& args, size_t at, const std::vector<std::string>& words) {
    return !words.empty() && args.size() - at >= words.size() &&
           std::equal(words.begin(), words.end(), args.begin() + static_cast<std::ptrdiff_t>(at));
}

bool same_name(const IniRef& ref, const std::string& section, const std::string& key) {
    return iequals(ref.section, section) && iequals(ref.key, key);
}

// The word of the check that a value from the file means. A word nobody knows stays as it is, the check is off.
std::string check_word(const Control& c, const std::string& value) {
    if (iequals(value, c.on)) return c.on;
    if (iequals(value, c.off)) return c.off;
    const std::optional<bool> meaning = re::settings::parse_switch(value);
    if (!meaning) return value;
    const bool inverted = re::settings::parse_switch(c.on) == false;  // "intro = no" ticks "Skip the intro"
    return *meaning != inverted ? c.on : c.off;
}

// The value as the control offers it: the word of a check, a choice in its own spelling. A choice the launcher does
// not offer stays as the file says it and is added to the list.
std::string offered_value(Control& c, const std::string& value) {
    if (c.kind == Kind::Check) return check_word(c, value);
    if (c.kind != Kind::Choice || c.editable || c.choices.empty()) return value;
    for (const Choice& choice : c.choices)
        if (iequals(choice.value, value)) return choice.value;
    c.choices.push_back({value, value, {}});
    return value;
}

// Whether save writes c into the file of spec: when it changed or moves from an older name, the found game folder,
// and everything into a new file of spec.write_all. A folder named with -data is for this start only.
bool to_save(const Control& c, const IniSpec& spec, bool existed, bool data_named) {
    bool here = false;
    for (const IniRef& ref : c.ini) here = here || ref.ini == spec.id;
    const bool folder_control = c.id == "game_dir" && !c.value.empty() && !data_named;
    const bool moves = c.from_former && (c.id != "game_dir" || folder_control);
    return here && (c.changed() || moves || folder_control || (spec.write_all && !existed));
}

// Whether the switch of c stands at args[*i]: then *value is what it sets, and *i is on the last word it took.
bool read_switch(const Control& c, const std::vector<std::string>& args, size_t* i, std::string* value) {
    const Switch& s = c.arg;
    const std::string& a = args[*i];
    if (s.form == Form::Flag) {
        // The longer form first: "-traffic 0" must not be read as "-traffic".
        if (matches(args, *i, s.off)) {
            *value = c.off;
            *i += s.off.size() - 1;
            return true;
        }
        if (!matches(args, *i, s.on)) return false;
        *value = c.on;
        *i += s.on.size() - 1;
        return true;
    }
    if (!s.name.empty() && s.name == a && *i + 1 < args.size()) {
        *value = args[++*i];
        if (!s.prefix.empty() && value->compare(0, s.prefix.size(), s.prefix) == 0) value->erase(0, s.prefix.size());
        for (const Choice& choice : c.choices)
            if (!choice.arg.empty() && choice.arg == *value) *value = choice.value;
        return true;
    }
    if (!s.name.empty() || s.prefix.empty() || a.compare(0, s.prefix.size(), s.prefix) != 0) return false;
    *value = a.substr(s.prefix.size());
    return true;
}

// The first control that is passed without a switch name: a bare argument belongs to it.
const Control* bare_control(const Model& model) {
    for (const Control& c : model.controls())
        if (c.has_arg && c.arg.form == Form::Value && c.arg.name.empty() && c.arg.prefix.empty()) return &c;
    return nullptr;
}

}  // namespace

Switches parse_switches(const std::vector<std::string>& args) {
    Switches s;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        const auto value = [&](std::string* out) {
            if (i + 1 < args.size())
                *out = args[++i];
            else
                s.errors.push_back(a);
        };
        if (a == "-background") {
            s.background = true;
        } else if (a == "-play") {
            s.play = true;
        } else if (a == "-save") {
            s.save = true;
        } else if (a == "-quit") {
            s.quit = s.background = true;
            if (i + 1 < args.size() && all_digits(args[i + 1])) s.quit_after = std::stoi(args[++i]);
        } else if (a == "-shot") {
            s.background = true;
            value(&s.shot);
        } else if (a == "-tab") {
            value(&s.tab);
        } else if (a == "-select") {
            value(&s.select);
        } else if (a == "-dump") {
            s.background = true;
            value(&s.dump);
        } else if (a == "-data") {
            value(&s.data);
        } else if (a == "-ini") {
            value(&s.ini);
        } else if (a == "-install") {
            value(&s.install);
        } else if (a == "-set") {
            std::string pair;
            value(&pair);
            const size_t eq = pair.find('=');
            if (eq != std::string::npos && eq > 0)
                s.set.emplace_back(pair.substr(0, eq), pair.substr(eq + 1));
            else if (eq == std::string::npos && pair.size() > 1 && pair[0] == '-')
                s.set.emplace_back(pair, std::string());  // a switch for the engine without a value
            else if (!pair.empty())
                s.errors.push_back(a + " " + pair);
        } else {
            s.rest.push_back(a);
        }
    }
    return s;
}

Launcher::Launcher(Info i, View& view) : info(std::move(i)), view_(view) {}

std::string Launcher::tr(const std::string& english, const std::vector<std::string>& parts) const {
    return fill(texts(english), parts);
}

void Launcher::notify(Severity severity, const std::string& text) {
    // Unattended runs never open a dialog: it would wait for a click that does not come.
    if (switches_.background)
        re::log_line("%s: %s", info.id.c_str(), text.c_str());
    else
        view_.message(severity, text);
}

int Launcher::choose(const std::string& question, const std::vector<std::string>& answers, int fallback) {
    if (switches_.background) return fallback;
    return view_.ask(question, answers, fallback);
}

void Launcher::use_mods(const std::string& dir, const std::string& engine_version, const std::string& api_version) {
    use_mods_ = true;
    mods_default_ = dir;
    mods.engine_version = engine_version;
    mods.api_version = api_version;
}

void Launcher::rescan_mods() {
    if (!use_mods_) return;
    std::string dir = model.value("mods_dir");
    if (dir.empty()) dir = mods_default_;
    if (!dir.empty()) dir = join_path(dir_, dir);
    mods.scan(dir);
}

// ---- ini ----

std::string Launcher::ini_path(const IniSpec& spec) const {
    // A file in the user folder exists only if the program folder could not be written (see save).
    return spec.beside_only ? join_path(dir_, spec.file) : re::data_file(info.id, dir_, spec.file);
}

bool Launcher::ini_allowed(size_t index) const {
    // Unattended runs neither read nor write the settings of the person, unless a file is named.
    return !switches_.background || (index == 0 && !switches_.ini.empty());
}

std::optional<std::string> Launcher::read_value(const Control&, const IniFile& ini, const IniRef& ref) {
    return ini.get(ref.section, ref.key);
}

bool Launcher::write_value(const Control& c, IniFile& ini, const std::string& ini_id) {
    const std::string value = c.normalized();
    if (c.size_pair) {
        int width = 0, height = 0;
        parse_size(value, &width, &height);  // anything else is "automatic": 0 and 0
        bool ok = true;
        if (c.ini[0].ini == ini_id) ok = ini.set(c.ini[0].section, c.ini[0].key, std::to_string(width)) && ok;
        if (c.ini[1].ini == ini_id) ok = ini.set(c.ini[1].section, c.ini[1].key, std::to_string(height)) && ok;
        return ok;
    }
    bool ok = true;
    for (const IniRef& ref : c.ini)
        if (ref.ini == ini_id) ok = ini.set(ref.section, ref.key, value) && ok;
    return ok;
}

std::optional<std::string> Launcher::read_former(const Control& c, const IniFile& ini,
                                                 const std::optional<std::string>& stored) {
    const IniRef& now = c.ini[0];
    for (const FormerName& old : c.former) {
        std::optional<std::string> value;
        if (stored) {
            // Names are found in any case. A line that is not spelled like the name of today was written under the old
            // one, so its value is still an old value.
            const std::string spelling = ini.spelling(now.section, now.key);
            if (same_name(now, old.section, old.key) && old.key != now.key && !spelling.empty() && spelling != now.key)
                value = stored;
        } else {
            value = read_value(c, ini, {now.ini, old.section, old.key});
            if (value && !old.height_key.empty()) {
                const auto height = read_value(c, ini, {now.ini, old.section, old.height_key});
                value = height ? std::optional<std::string>(*value + "x" + *height) : std::nullopt;
            }
        }
        if (value) value = c.convert(old, *value);
        if (value) return value;
    }
    return std::nullopt;
}

void Launcher::drop_former(const Control& c, IniFile& ini) const {
    const std::string& file = c.ini[0].ini;
    for (const FormerName& old : c.former)
        for (const std::string* key : {&old.key, &old.height_key}) {
            if (key->empty()) continue;
            // The old name can be a name of today, of this control in another case or of another control: that line
            // stays.
            bool in_use = false;
            for (const Control& other : model.controls())
                for (const IniRef& ref : other.ini) {
                    if (ref.ini != file || !same_name(ref, old.section, *key)) continue;
                    in_use = true;
                    if (&other == &c) ini.respell(ref.section, ref.key);
                }
            while (!in_use && ini.remove(old.section, *key)) {
            }
        }
}

void Launcher::load_inis(bool keep_changed) {
    std::map<std::string, IniFile> files;
    for (size_t i = 0; i < inis_.size(); ++i) {
        IniFile ini(inis_[i].ansi);
        if (ini_allowed(i) || inis_[i].read_unattended)
            ini.load(i == 0 && !switches_.ini.empty() ? switches_.ini : ini_path(inis_[i]));
        files.emplace(inis_[i].id, std::move(ini));
    }
    for (Control& c : model.controls()) {
        if (c.ini.empty() || (keep_changed && c.id == "game_dir")) continue;  // the folder is already decided
        const bool keep = keep_changed && c.changed();
        const auto file = files.find(c.ini[0].ini);
        std::optional<std::string> stored = stored_value(c, files);
        c.from_former = false;
        if (file != files.end() && !developer_page(c.page)) {
            if (auto old = read_former(c, file->second, stored)) {
                stored = std::move(old);
                c.from_former = true;
            }
        }
        const std::string value = offered_value(c, stored ? *stored : c.initial);
        c.loaded = value;
        if (!keep) c.value = value;
    }
}

std::optional<std::string> Launcher::stored_value(const Control& c, const std::map<std::string, IniFile>& files) {
    std::optional<std::string> stored;
    const auto file = files.find(c.ini[0].ini);
    // A developer switch is for one start: what an older version stored for it is not taken over.
    if (file != files.end() && !developer_page(c.page)) stored = read_value(c, file->second, c.ini[0]);
    if (!c.size_pair) return stored;
    std::optional<std::string> height;
    const auto second = files.find(c.ini[1].ini);
    if (second != files.end()) height = read_value(c, second->second, c.ini[1]);
    if (stored && height) return *stored + "x" + *height;
    return std::nullopt;
}

bool Launcher::developer_page(const std::string& id) const {
    for (const Page& page : model.pages())
        if (page.id == id) return page.developer;
    return false;
}

bool Launcher::save() {
    if (report(validate(true))) return false;
    for (size_t i = 0; i < inis_.size(); ++i)
        if (ini_allowed(i) && !save_ini(i)) return false;
    if (use_mods_ && mods.dirty() && (!switches_.background || !switches_.ini.empty()) && !mods.save(info.title)) {
        notify(Severity::Error, tr("Could not save %1.", {join_path(mods.dir(), "load_order.txt")}));
        return false;
    }
    model.commit();
    for (Control& c : model.controls()) c.from_former = false;
    return true;
}

// A file that cannot be written goes to the user folder, unless it was named or must lie beside the game.
bool Launcher::save_ini(size_t index) {
    const IniSpec& spec = inis_[index];
    const bool named = index == 0 && !switches_.ini.empty();
    const std::string path = named ? switches_.ini : ini_path(spec);
    IniFile ini(spec.ansi);
    const bool existed = ini.load(path);  // read again: the engine may have written it meanwhile
    const std::string before = ini.text();
    for (const Control& c : model.controls()) {
        if (!to_save(c, spec, existed, !switches_.data.empty())) continue;
        if (!write_value(c, ini, spec.id)) {
            report({{c.id, c.page, tr("%1: \"%2\" has characters the game cannot read.", {texts(c.label), c.value})}});
            return false;
        }
        if (c.ini[0].ini == spec.id) drop_former(c, ini);
    }
    if (ini.text() == before || ini.save(path)) return true;
    const std::string fallback = join_path(user_dir(info.id), spec.file);
    if (named || spec.beside_only || !ini.save(fallback)) {
        notify(Severity::Error, tr("Could not save %1.", {path}));
        return false;
    }
    notify(Severity::Warning, tr("Saved to %1 instead.", {fallback}));
    return true;
}

// ---- game folder ----

FolderState Launcher::check_folder(const std::string& folder) {
    if (!model.find("game_dir")) return {true, Severity::Ok, tr("Ready to play.")};
    if (folder.empty()) return {false, Severity::Error, tr("No game folder selected.")};
    if (!dir_exists(folder)) return {false, Severity::Error, tr("This folder does not exist: %1", {folder})};
    std::string ansi;
    if (info.ansi_paths && !to_ansi(folder, &ansi))
        return {false, Severity::Error, tr("The game cannot read this path: %1", {folder})};
    return {true, Severity::Ok, tr("Ready to play.")};
}

std::string Launcher::find_folder(const std::string& stored) {
    if (!stored.empty() && check_folder(stored).ok) return stored;
    std::vector<std::string> candidates = folder_candidates();
    candidates.push_back(dir_);
    for (const std::string& dir : candidates)
        if (!dir.empty() && check_folder(dir).ok) return dir;
    return stored;
}

// ---- start ----

bool Launcher::apply(const std::string& id, const std::string& value) {
    const Control* c = model.find(id);
    if (!c || !model.set(c->id, value)) return false;
    const std::string key = c->id;
    if (key == "game_dir") {
        load_inis(true);  // the ini files may lie in the game folder
        recheck();
        rescan_mods();
        loaded();
    } else if (key == "mods_dir") {
        rescan_mods();
    }
    changed(key);
    return true;
}

std::vector<Launcher::Preset> Launcher::presets(const std::vector<std::string>& args) {
    std::vector<Preset> out;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        const Control* hit = nullptr;
        std::string value;
        for (const Control& c : model.controls())
            if (c.has_arg && read_switch(c, args, &i, &value)) {
                hit = &c;
                break;
            }
        if (hit) {
            out.push_back({hit->id, value, hit->arg.form == Form::Each});
            continue;
        }
        const auto next = [&]() { return i + 1 < args.size() ? args[++i] : std::string(); };
        if (!a.empty() && a[0] == '-') {
            if (!launcher_switch(a, next)) switches_.errors.push_back(tr("Unknown switch: %1", {a}));
            continue;
        }
        const Control* bare = bare_control(model);
        if (bare)
            out.push_back({bare->id, a, false});
        else
            switches_.errors.push_back(tr("Unknown switch: %1", {a}));
    }
    return out;
}

bool Launcher::apply_set(const std::string& name, const std::string& value) {
    if (apply(name, value)) return true;
    if (use_mods_ && lower(name).compare(0, 5, "mods/") == 0) {
        const int index = mods.index_of(name.substr(5));
        if (index >= 0) mods.enable(static_cast<size_t>(index), value != "0");
        return index >= 0;
    }
    for (const Control& c : model.controls()) {
        bool hit = c.has_arg && !c.arg.name.empty() && c.arg.name == name;
        for (const IniRef& ref : c.ini) hit = hit || iequals(ref.section + "." + ref.key, name);
        if (hit) return apply(c.id, value);
    }
    // A switch of the engine that has no control: handed on with the start.
    if (name.size() < 2 || name[0] != '-' || model.find(name)) return false;
    passed_.push_back(name);
    if (!value.empty()) passed_.push_back(value);
    return true;
}

std::vector<std::string> Launcher::engine_arguments(const std::vector<std::string>& extra) {
    std::vector<std::string> args = arguments();
    args.insert(args.end(), extra.begin(), extra.end());
    args.insert(args.end(), passed_.begin(), passed_.end());
    return args;
}

void Launcher::reload() {
    load_inis(true);
    recheck();
    rescan_mods();
    loaded();
    view_.refresh();
}

void Launcher::start(const std::string& launcher_dir, const std::vector<std::string>& args) {
    dir_ = launcher_dir;
    passed_.clear();
    switches_ = parse_switches(args);
    for (std::string& e : switches_.errors) e = tr("%1 needs a value.", {e});
    if (!info.env_prefix.empty()) {
        const std::string name = info.env_prefix + "_BACKGROUND";
        const std::string value = env_value(name);
        if (!value.empty() && value != "0") switches_.background = true;
        if (switches_.background) set_env(name, "1");  // the engine inherits it
    }
    texts.language = system_language();
    declare();
    const std::vector<Preset> given = presets(switches_.rest);
    load_inis(false);
    if (Control* c = model.find("game_dir")) {
        const std::string stored = c->value;
        c->value = switches_.data.empty() ? find_folder(stored) : switches_.data;
        // A folder that was found by itself or named for this start is not a change the person has to decide about.
        c->loaded = c->value;
        load_inis(true);
    } else if (!switches_.data.empty()) {
        switches_.errors.push_back(tr("Unknown switch: %1", {"-data"}));
    }
    recheck();
    rescan_mods();
    loaded();
    for (const Preset& p : given) {
        const std::string before = model.value(p.id);
        apply(p.id, p.append && !before.empty() ? before + " " + p.value : p.value);
    }
    for (const auto& pair : switches_.set)
        if (!apply_set(pair.first, pair.second)) switches_.errors.push_back(tr("Unknown setting: %1", {pair.first}));
}

std::optional<int> Launcher::run_switches() {
    if (!switches_.errors.empty()) {
        for (const std::string& e : switches_.errors) notify(Severity::Error, e);
        return 2;
    }
    if (!switches_.install.empty() && !install_mod(switches_.install)) return 1;
    if (!switches_.tab.empty()) {
        const std::vector<Page> pages = model.visible_pages();
        std::string tab = switches_.tab;
        if (all_digits(tab) && std::stoul(tab) < pages.size()) tab = pages[std::stoul(tab)].id;
        view_.show(tab, std::string());
    }
    if (switches_.save && !save()) return 1;
    if (!switches_.dump.empty() && !write_file(switches_.dump, join_command_line(engine_arguments()) + "\n")) return 1;
    if (!switches_.shot.empty()) {
        view_.refresh();
        if (!view_.screenshot(switches_.shot)) return 1;
    }
    if (switches_.play) {
        if (!play()) return folder_state_.ok ? 1 : 3;
        return engine_exit_code_;
    }
    if (switches_.quit && switches_.quit_after > 0) return std::nullopt;  // the view closes itself
    if (switches_.background || switches_.quit) return 0;
    return std::nullopt;
}

// ---- events ----

bool Launcher::set(const std::string& id, const std::string& value) {
    if (!apply(id, value)) return false;
    view_.refresh();
    return true;
}

KeyBinding Launcher::bind_key(const std::string& id, size_t slot, const std::string& name) {
    const KeyBinding result = model.bind_key(id, slot, name);
    for (const std::string& key : result.changed) changed(key);
    if (!result.changed.empty()) view_.refresh();
    return result;
}

void Launcher::press(const std::string& id, Progress& progress) {
    const Control* c = model.find(id);
    if (c && !c->url.empty() && !background()) open_path(c->url);
    pressed(id, progress);
}

Control& Launcher::add_match_report(const std::string& page, const std::string& game, const std::string& version,
                                    const std::string& mode, const std::string& url) {
    Control& tick = model.add(page, Kind::Check, "match_report", "Send an anonymous match report")
                        .with_default("0")
                        .in_group("Match report")
                        .with_help(
                            "Help us find problems: after a network game, send a small anonymous report "
                            "(ping, lost packets, how the game ended). Off unless you tick it.");
    Control& example = model.add(page, Kind::Message, "match_report_example", "This is what a report looks like")
                           .in_group("Match report");
    example.with_default(re::match::example_text(game, version, mode));
    model.add(page, Kind::Button, "match_report_page", "What we collect and why").in_group("Match report").url = url;
    return tick;
}

std::string Launcher::engine_path() const {
    for (const std::string& name : info.engines) {
        const std::string path = join_path(dir_, name + kExe);
        if (file_exists(path)) return path;
    }
    return std::string();
}

bool Launcher::close_after_play() {
    const Control* c = model.find("close_on_play");
    return !c || c->checked();
}

std::string Launcher::play_blocker() {
    if (!folder_state_.ok) return folder_state_.text;
    if (engine_path().empty())
        return tr("The game program is missing: %1", {info.engines.empty() ? std::string() : info.engines[0] + kExe});
    return std::string();
}

std::vector<Problem> Launcher::validate(bool stored_only) {
    return model.validate(stored_only, [this](const std::string& s) { return texts(s); });
}

bool Launcher::report(const std::vector<Problem>& problems) {
    if (problems.empty()) return false;
    view_.show(problems[0].page, problems[0].control);
    std::string text;
    for (const Problem& p : problems) text += (text.empty() ? "" : "\n") + p.text;
    notify(Severity::Error, text);
    return true;
}

bool Launcher::play(const std::vector<std::string>& extra) {
    reload();
    // Pressed again while the launcher is about to close: the game is already starting, a second one is not wanted.
    if (watch_until_ && game_ended_ && !game_ended_() && close_after_play()) return true;
    const std::string blocker = play_blocker();
    if (!blocker.empty()) {
        notify(Severity::Error, blocker);
        return false;
    }
    if (report(validate(false)) || !save()) return false;
    Run r;
    r.exe = engine_path();
    r.args = engine_arguments(extra);
    r.dir = dir_;
    if (switches_.background) {
        r.wait = r.inherit_output = true;
        r.timeout_ms = kBackgroundTimeoutMs;
    } else {
        r.watch = start_watch_ms > 0 || !close_after_play();
    }
    re::log_line("%s: %s %s", info.id.c_str(), r.exe.c_str(), join_command_line(r.args).c_str());
    const RunResult result = run_engine(r);
    if (!result.started) {
        notify(Severity::Error, tr("The game could not be started: %1", {result.error}));
        return false;
    }
    if (r.wait) engine_exit_code_ = result.exit_code;
    if (result.timed_out) {
        notify(Severity::Error, tr("The game did not end in time."));
        return false;
    }
    if (switches_.background) return true;
    game_ended_ = result.ended;
    watch_until_.reset();
    if (game_ended_ && start_watch_ms > 0) watch_until_ = re::now_seconds() + start_watch_ms / 1000.0;
    if (!game_ended_ && close_after_play()) view_.close();
    return true;
}

void Launcher::tick(bool busy) {
    if (!game_ended_) return;
    const std::optional<int> code = game_ended_();
    if (watch_until_ && (code || re::now_seconds() >= *watch_until_)) {
        watch_until_.reset();
        if (code && *code != 0) {
            start_failed(*code);
        } else if (!busy && !unsaved() && close_after_play()) {
            game_ended_ = nullptr;
            view_.close();
            return;
        }
    }
    // A launcher that stayed open keeps polling after the startup watch. Wait for any model readers to finish.
    if (code && !busy) {
        game_ended_ = nullptr;
        reload();
    }
}

void Launcher::start_failed(int exit_code) {
    engine_exit_code_ = exit_code;
    re::log_line("%s: the game ended right after the start, exit code %d", info.id.c_str(), exit_code);
    if (info.log_file.empty()) {
        notify(Severity::Error, tr("The game ended right after the start."));
        return;
    }
    const std::string path = re::data_file(info.id, dir_, info.log_file);
    view_.offer(Severity::Error, tr("The game ended right after the start. The log says why: %1", {path}),
                tr("Open the log"), [path] { open_path(path); });
}

bool Launcher::may_close() {
    if (switches_.background || !unsaved()) return true;
    const int answer = choose(tr("Save the changes?"), {tr("Save"), tr("Discard"), tr("Cancel")}, 2);
    return answer == 1 || (answer == 0 && save());
}

bool Launcher::install_mod(const std::string& zip, Progress* progress) {
    if (!use_mods_ || mods.dir().empty()) {
        notify(Severity::Error, tr("Unknown switch: %1", {"-install"}));
        return false;
    }
    InstallResult result = mods.install(zip, false, progress);
    // The safe answer comes first and is the one for Esc.
    if (result.exists && choose(tr("The mod folder \"%1\" already exists. Overwrite?", {result.folder}),
                                {tr("Cancel"), tr("Overwrite")}, 0) == 1)
        result = mods.install(zip, true, progress);
    if (!result.ok) {
        notify(Severity::Error, tr("The mod could not be installed: %1", {result.error}));
        return false;
    }
    // The command line installs without a later Save, so the order is written right away.
    if (!switches_.install.empty() && !mods.save(info.title)) return false;
    notify(Severity::Ok, tr("Mod installed: %1", {result.folder}));
    view_.refresh();
    return true;
}

void Launcher::reset_defaults(const std::string& page) {
    model.reset(page);
    rescan_mods();
    changed(std::string());
    view_.refresh();
}

Status Launcher::status() {
    // Order: what blocks Play, then what Save would refuse, then warnings.
    const std::string blocker = play_blocker();
    if (!blocker.empty()) return {Severity::Error, blocker};
    const std::vector<Problem> problems = validate(false);
    if (!problems.empty()) return {Severity::Warning, problems[0].text};
    const std::vector<KeyConflict> keys = model.key_conflicts();
    if (!keys.empty()) {
        const Control* a = model.find(keys[0].first);
        const Control* b = model.find(keys[0].second);
        return {Severity::Warning,
                tr("%1 is used twice: %2 and %3.", {keys[0].key, name_beside(*a, *b), name_beside(*b, *a)})};
    }
    for (const Mod& m : mods.list())
        if (m.enabled && !m.problem.empty()) return {Severity::Warning, tr("Mod \"%1\": %2", {m.info.name, m.problem})};
    return {folder_state_.severity, folder_state_.text};
}

std::string Launcher::name_beside(const Control& c, const Control& other) const {
    const std::string label = texts(c.label);
    return c.group.empty() || c.group == other.group ? label : label + " (" + texts(c.group) + ")";
}

std::string Launcher::command_preview() {
    std::string exe = engine_path();
    if (exe.empty() && !info.engines.empty()) exe = info.engines[0] + kExe;
    const std::string args = join_command_line(engine_arguments());
    return quote_argument(file_name(exe)) + (args.empty() ? "" : " " + args);
}

}  // namespace re::launcher
