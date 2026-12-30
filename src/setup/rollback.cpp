// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The way back of an installation with Spec::long_step.
#include <string>
#include <utility>
#include <vector>

#include "parts.h"
#include "re/file.h"
#include "re/setup.h"

namespace re::setup::detail {

void Rollback::add_new_dirs(const std::string& dir) {
    if (dir.empty() || dir_exists(dir)) return;
    new_dirs_.insert(dir);
    add_new_dirs(parent_dir(dir));
}

bool Rollback::remember(std::string* error) {
    const std::string& dir = places_.install_dir;
    const std::string uninstaller = join_path(dir, spec_.uninstaller);
    update_ = file_exists(uninstaller);
    std::vector<std::string> paths = {uninstaller};
    for (const File& file : spec_.files) paths.push_back(join_path(dir, file.name));
    for (const Remember& remember : spec_.remember) paths.push_back(join_path(dir, remember.file));
    for (const Link& link : spec_.links) paths.push_back(link_path(link, places_));
    // Logs and caches: one that was there is not worth keeping, a new one goes.
    for (const std::string& name : spec_.remove)
        if (!file_exists(join_path(dir, name))) paths.push_back(join_path(dir, name));
    for (const std::string& path : paths) {
        if (path.empty()) continue;
        SavedFile saved{path, std::nullopt};
        if (file_exists(path)) {
            std::string data;
            if (!read_file(path, &data)) {
                if (error) *error = "Could not read " + path + ".";
                return false;
            }
            saved.data = std::move(data);
        }
        files_.push_back(std::move(saved));
    }
    for (const std::string& target : {dir, places_.menu_dir, places_.desktop_dir}) add_new_dirs(target);
    apps_entry_ = read_apps_entry(places_);
    return true;
}

bool Rollback::undo(bool hook_ran) const {
    if (hook_ran && !update_ && spec_.after_uninstall) spec_.after_uninstall(places_);
    bool ok = true;
    for (const SavedFile& file : files_) {
        if (!file.data) {
            ok = remove_file(file.path) && ok;
            continue;
        }
        // Unchanged ones stay untouched: the installed copy of the setup may be the program that runs.
        std::string now;
        if (read_file(file.path, &now) && now == *file.data) continue;
        ok = write_file(file.path, *file.data) && ok;
    }
    ok = restore_apps_entry(places_, apps_entry_) && ok;
    // Only empty ones go: what a player or the hook has put there stays.
    for (auto dir = new_dirs_.rbegin(); dir != new_dirs_.rend(); ++dir) remove_dir(*dir);
    return ok;
}

}  // namespace re::setup::detail
