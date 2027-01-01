// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The launcher without a look: a game derives from Launcher, describes its pages and controls in declare() and
// overrides the steps it needs to replace or extend. A view (window) implements View. The core includes no window
// header and knows no game. See docs/launcher.md.
//
//   class MyLauncher : public re::launcher::Launcher {
//       void declare() override { add_ini({"game", "mygame.ini"}); model.add_page("game", "Game"); ... }
//   };
//   MyLauncher launcher(info, view);
//   launcher.start(re::launcher::executable_dir(), re::launcher::process_arguments(argc, argv));
//   if (auto code = launcher.run_switches()) return *code;
//   // else: show the window, call set/press/save/play/may_close from its events
//
// The launcher's own switches: -background, -shot FILE, -quit [SECONDS], -play, -save, -set ID=VALUE (ID may also be
// section.key, the switch name of a control or mods/FOLDER; -set -NAME[=VALUE] without a control goes to the engine),
// -tab PAGE or number, -select ROW (read by the view), -dump FILE (writes the engine's command line, shows nothing),
// -data FOLDER, -install ZIP, -ini FILE (the first ini), and every switch of a control as a preset.
#pragma once
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "re/launcher/ini.h"
#include "re/launcher/model.h"
#include "re/launcher/mods.h"
#include "re/launcher/picture.h"
#include "re/launcher/system.h"

namespace re::launcher {

struct Info {
    std::string id;                    // "re-gruntz": log, user folder
    std::string title;                 // window and messages
    std::string version;               // shown by the view
    std::string env_prefix;            // "GRUNTZ": GRUNTZ_BACKGROUND, set for the engine too
    std::vector<std::string> engines;  // exe names beside the launcher without ".exe", the first that exists wins
    bool ansi_paths = false;           // the engine opens files with the ANSI functions of Windows
    // The game's log, shown when the game ends right after the start: an absolute path, or a name that is looked up
    // with re::data_file(id, <folder of the launcher>, log_file). Empty: no path is shown.
    std::string log_file{};
};

// How long the launcher watches the game after Play before it closes itself, see Launcher::start_watch_ms.
constexpr int kStartWatchMs = 10000;

struct IniSpec {
    std::string id;          // IniRef::ini
    std::string file;        // name beside the launcher, see ini_path()
    bool ansi = false;       // the engine reads it with the ANSI functions of Windows
    bool write_all = false;  // a new file gets every value, not only the changed ones
    // The engine reads it beside the program only: no copy in the user folder, a failed write is an error.
    bool beside_only = false;
    // The launcher's own file: unattended runs read it too (the game folder a setup wrote), they never write it.
    bool read_unattended = false;
};

enum class Severity { Ok, Warning, Error };

struct Status {
    Severity severity = Severity::Ok;
    std::string text;
};

struct FolderState {
    bool ok = false;  // Play is possible
    Severity severity = Severity::Error;
    std::string text;
};

// What the window has to do. Everything else is in the model.
class View {
public:
    virtual ~View() = default;
    virtual void refresh() = 0;  // values, states, choices or the status changed
    virtual void show(const std::string& page, const std::string& control) = 0;  // open the page and mark the control
    virtual void message(Severity severity, const std::string& text) = 0;
    // A question with buttons; the index of the answer. fallback is the answer to Esc.
    virtual int ask(const std::string& question, const std::vector<std::string>& answers, int fallback) = 0;
    // A system dialog; "" if cancelled.
    virtual std::string pick(PathKind kind, const std::string& title, const std::string& filter,
                             const std::string& start) = 0;
    virtual bool screenshot(const std::string& file) = 0;  // the picture of the window, without showing it
    virtual void close() = 0;
    // A message with a button that does something. A view without such a button shows the plain sentence.
    virtual void offer(Severity severity, const std::string& text, const std::string& /*action*/,
                       const std::function<void()>& /*act*/) {
        message(severity, text);
    }
};

// The launcher's own texts; a game adds its labels and may replace any of them. Keys are the English texts.
class Texts {
public:
    Texts();  // with German for the core messages
    std::string language = "en";
    void add(const std::string& lang, const std::string& english, const std::string& translated);
    std::string operator()(const std::string& english) const;

private:
    std::map<std::string, std::map<std::string, std::string>> texts_;
};

struct Switches {
    bool background = false, play = false, save = false, quit = false;
    int quit_after = 0;  // seconds, the view closes itself then
    std::string shot, tab, select, dump, data, ini, install;
    std::vector<std::pair<std::string, std::string>> set;
    std::vector<std::string> rest;  // neither a launcher switch: presets for controls, or unknown
    std::vector<std::string> errors;
};

Switches parse_switches(const std::vector<std::string>& args);

class Launcher {
public:
    Launcher(Info info, View& view);
    virtual ~Launcher() = default;
    Launcher(const Launcher&) = delete;
    Launcher& operator=(const Launcher&) = delete;

    Info info;
    Model model;
    Texts texts;
    Mods mods;

    // Declares, reads the ini files, finds and checks the game folder and applies the switches.
    void start(const std::string& launcher_dir, const std::vector<std::string>& args);
    // Does what -play, -save, -shot and -install ask for. A value: end with this exit code, no window needed.
    std::optional<int> run_switches();

    // ---- events of the view ----
    bool set(const std::string& id, const std::string& value);  // the user changed a control
    // Captures a key for the view and notifies the game about every control that changed.
    KeyBinding bind_key(const std::string& id, size_t slot, const std::string& name);
    // A button. With long_running the view calls this on its own thread: the hook reads what it needs and reports
    // through progress, it changes the model in finished() only.
    void press(const std::string& id, Progress& progress);
    virtual void finished(const std::string& /*id*/) {}  // a long_running button is done, on the view's thread
    virtual bool save();
    virtual bool play(const std::vector<std::string>& extra = {});
    virtual bool may_close();                                                // asks about unsaved changes
    bool install_mod(const std::string& zip, Progress* progress = nullptr);  // progress: from a worker thread
    void reset_defaults(const std::string& page = "*");

    // Play watches the game for this time and only then closes the launcher: a game that ends with an error meanwhile
    // gets a message instead. 0: closes at once. Only for a view that calls tick() from its loop; BoxView does and sets
    // kStartWatchMs.
    int start_watch_ms = 0;
    // busy: an action runs on another thread, so the launcher must not close now.
    void tick(bool busy = false);

    Status status();  // the line under the Play button
    // The label of `c` as a message about it and `other` names it: with the group if the two are in different ones
    // ("Accelerate (Player 2)"), the labels of two players are the same.
    std::string name_beside(const Control& c, const Control& other) const;
    const FolderState& folder_state() const { return folder_state_; }
    std::string command_preview();
    const Switches& switches() const { return switches_; }
    bool background() const { return switches_.background; }
    int engine_exit_code() const { return engine_exit_code_; }

    // ---- for hooks ----
    View& view() { return view_; }
    const std::string& dir() const { return dir_; }  // folder of the launcher
    std::string folder() const { return model.value("game_dir"); }
    std::string engine_path() const;  // "" if no engine lies beside the launcher
    std::string tr(const std::string& english, const std::vector<std::string>& parts = {}) const;
    // Title picture cut from the player's data (never from the repo); the view asks after every change of the folder.
    virtual Picture title_picture() { return {}; }
    void add_ini(IniSpec spec) { inis_.push_back(std::move(spec)); }
    void recheck() { folder_state_ = check_folder(folder()); }  // after a change check_folder depends on
    // Turns the mod list on. dir: the default mods folder, a control "mods_dir" overrides it.
    void use_mods(const std::string& dir, const std::string& engine_version = "", const std::string& api_version = "");
    void reload();  // reads the ini files again, changed values stay
    // The controls of the anonymous match report (re/match_report.h): the tick box "match_report", off by default, a
    // complete example record and a button to the public page. game and mode as the game sends them. Returns the tick
    // box: the game says where it is stored and how the engine hears of it.
    Control& add_match_report(const std::string& page, const std::string& game, const std::string& version,
                              const std::string& mode, const std::string& url);

protected:
    // ---- the steps a game replaces or extends ----
    virtual void declare() = 0;  // inis, pages, controls
    virtual std::string ini_path(const IniSpec& spec) const;
    // false: ini number index is neither read nor written (unattended runs, unless -ini names the first one).
    virtual bool ini_allowed(size_t index) const;
    // Folders to try when no folder is stored: -data is handled before, the launcher's folder is tried after them.
    virtual std::vector<std::string> folder_candidates() { return {}; }
    virtual std::string find_folder(const std::string& stored);
    virtual FolderState check_folder(const std::string& folder);
    virtual std::optional<std::string> read_value(const Control& c, const IniFile& ini, const IniRef& ref);
    virtual bool write_value(const Control& c, IniFile& ini, const std::string& ini_id);
    virtual void loaded() {}                            // after start and reload: fill lists, import old settings
    virtual void changed(const std::string& /*id*/) {}  // a value changed
    virtual void pressed(const std::string& /*id*/, Progress& /*progress*/) {}
    virtual std::vector<Problem> validate(bool stored_only);
    virtual std::string play_blocker();  // why Play is greyed, "" if it is not
    virtual std::vector<std::string> arguments() { return model.arguments(); }
    virtual std::vector<ModConflict> mod_conflicts() { return mods.file_conflicts(); }
    virtual RunResult run_engine(const Run& r) { return run(r); }
    virtual bool close_after_play();  // false if a control "close_on_play" is unchecked
    // A switch of the command line that is neither the launcher's nor a control's. next() takes its value. Called
    // after declare() and before the ini files are read, so it can decide where they are.
    virtual bool launcher_switch(const std::string& /*name*/, const std::function<std::string()>& /*next*/) {
        return false;
    }

public:
    std::vector<ModConflict> conflicts() { return mod_conflicts(); }
    std::vector<Problem> problems(bool stored_only = false) { return validate(stored_only); }
    std::string play_problem() { return play_blocker(); }

private:
    struct Preset {
        std::string id, value;
        bool append;  // one item more for a list switch
    };
    void load_inis(bool keep_changed);
    // What the file has for c under the name of today, width and height together for a size.
    std::optional<std::string> stored_value(const Control& c, const std::map<std::string, IniFile>& files);
    bool save_ini(size_t index);
    // The value under an older name of the control. stored: what the file has under the name of today.
    std::optional<std::string> read_former(const Control& c, const IniFile& ini,
                                           const std::optional<std::string>& stored);
    // After write_value: removes the lines under the older names of the control.
    void drop_former(const Control& c, IniFile& ini) const;
    bool apply(const std::string& id, const std::string& value);
    bool apply_set(const std::string& name, const std::string& value);  // -set
    // arguments(), then extra, then the switches that -set hands to the engine.
    std::vector<std::string> engine_arguments(const std::vector<std::string>& extra = {});
    bool developer_page(const std::string& id) const;
    void notify(Severity severity, const std::string& text);
    int choose(const std::string& question, const std::vector<std::string>& answers, int fallback);
    void rescan_mods();
    bool report(const std::vector<Problem>& problems);
    bool unsaved() const { return model.dirty() || (use_mods_ && mods.dirty()); }
    void start_failed(int exit_code);
    std::vector<Preset> presets(const std::vector<std::string>& args);

    View& view_;
    std::string dir_, mods_default_;
    std::vector<std::string> passed_;  // -set -name: switches for the engine without a control
    std::vector<IniSpec> inis_;
    Switches switches_;
    FolderState folder_state_;
    bool use_mods_ = false;
    int engine_exit_code_ = 0;
    std::function<std::optional<int>()> game_ended_;  // see RunResult::ended
    std::optional<double> watch_until_;               // startup watch only, in re::now_seconds()
};

}  // namespace re::launcher
