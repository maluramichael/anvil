// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Mods: one folder per mod with an optional mod.ini (re/mod_manifest.h), order and on/off in load_order.txt (one folder
// per line, the top line wins, "# folder" is switched off).
#pragma once
#include <string>
#include <vector>

#include "re/mod_manifest.h"

namespace re {
namespace launcher {

// Long actions (a button with long_running, a mod install) report here; the view runs them on a worker thread.
class Progress {
public:
    virtual ~Progress() = default;
    virtual void report(double /*fraction*/, const std::string& /*text*/) {}
    virtual bool cancelled() { return false; }
};

struct Mod {
    std::string folder;  // line of load_order.txt: folder name or full path
    std::string dir;     // full path
    bool enabled = false;
    bool exists = true;  // false: enabled in load_order.txt, but the folder is gone
    bool has_manifest = false;
    ModManifest info;     // name falls back to the folder name
    std::string problem;  // why the engine would skip it (or its script), "" if fine
};

// loser empty: not a file conflict but a note about the mods, shown as "what" alone.
struct ModConflict {
    std::string what, winner, loser;  // winner and loser are mod names
};

struct InstallResult {
    bool ok = false;
    bool exists = false;  // the folder is there and overwrite was false
    std::string folder;
    size_t files = 0;
    std::string error;  // English
};

class Mods {
public:
    std::string engine_version, api_version;  // for min_engine and api of mod.ini, empty: not checked

    // Reads dir. A rescan of the same folder keeps unsaved ticks and order.
    void scan(const std::string& dir);
    const std::string& dir() const { return dir_; }
    const std::vector<Mod>& list() const { return mods_; }

    void enable(size_t index, bool on);
    size_t move(size_t index, int delta);  // the new index
    int index_of(const std::string& folder) const;

    std::string load_order(const std::string& title) const;  // title: first comment line
    bool save(const std::string& title);                     // writes load_order.txt
    bool dirty() const;

    // Files that two enabled mods both bring, mod.ini aside.
    std::vector<ModConflict> file_conflicts() const;
    // Unpacks a .zip into the mods folder, checks every name and CRC before the first byte is written, and enables the
    // mod behind the last enabled one. overwrite replaces files of an existing folder. Cancelling works during the
    // check only: once files are written the install runs to the end.
    InstallResult install(const std::string& zip_path, bool overwrite, Progress* progress = nullptr);

private:
    Mod make(const std::string& folder, bool enabled) const;
    std::string saved_state() const;

    std::string dir_;
    std::vector<Mod> mods_;
    std::string saved_;
};

}  // namespace launcher
}  // namespace re
