// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The order of the steps. What asks Windows is in install_win32.cpp; without it nothing here links.
#include <string>
#include <vector>

#include "parts.h"
#include "re/file.h"
#include "re/ini.h"
#include "re/setup.h"

namespace re::setup {
namespace {

const char* const kNew = ".new";  // a file that waits to replace the installed one

bool fail(std::string* error, const std::string& text) {
    if (error) *error = text;
    return false;
}

bool fail_in_use(std::string* error, const std::string& path) {
    return fail(error, "Could not replace or remove " + path +
                           ". Is the game or the launcher still running? Close it and try again.");
}

// Puts the new files beside the old ones, so a full disk or a broken setup leaves an installation as it was.
bool stage_files(const Spec& spec, const std::string& dir, const Payload& payload, std::string* error) {
    for (const File& file : spec.files) {
        const Blob blob = payload(file.id);
        if (!blob.data || !blob.size)
            return fail(error, "The setup is damaged, it does not contain " + file.name + ".");
        const std::string path = join_path(dir, file.name);
        if (!write_file(path + kNew, std::string(static_cast<const char*>(blob.data), blob.size)))
            return fail(error, "Could not write " + path + ".");
    }
    return true;
}

bool write_programs(const Spec& spec, const std::string& dir, const Payload& payload, std::string* error) {
    std::vector<std::string> targets;
    targets.reserve(spec.files.size() + 1);
    for (const File& file : spec.files) targets.push_back(join_path(dir, file.name));
    const std::string self = detail::running_exe(), uninstaller = join_path(dir, spec.uninstaller);
    const bool runs_installed = detail::same_file(self, uninstaller);
    if (!runs_installed) targets.push_back(uninstaller);
    // All of them first: a new engine beside an old launcher would be worse than no update.
    for (const std::string& path : targets)
        if (!detail::can_replace(path)) return fail_in_use(error, path);

    bool ok = stage_files(spec, dir, payload, error);
    // The copy of a setup from a read-only medium is read-only too.
    if (ok && !runs_installed &&
        !(copy_file(self, uninstaller + kNew, true) && detail::make_writable(uninstaller + kNew)))
        ok = fail(error, "Could not write " + uninstaller + ".");
    for (const std::string& path : targets)
        if (ok && !replace_file(path + kNew, path)) ok = fail_in_use(error, path);
    if (!ok)
        for (const std::string& path : targets) remove_file(path + kNew);
    return ok;
}

bool remember_game(const Remember& remember, const std::string& dir, const std::string& game) {
    const std::string path = join_path(dir, remember.file);
    // The profile functions take a file without a byte order mark for ANSI.
    IniFile ini(remember.utf16);
    if (!ini.load(path) && file_exists(path)) return false;  // unreadable: saving would drop the player's settings
    if (remember.only_if_missing && !ini.get(remember.section, remember.key).value_or("").empty()) return true;
    ini.set_utf16(remember.utf16);
    return ini.set(remember.section, remember.key, game) && ini.save(path);
}

bool make_links(const Spec& spec, const Places& places, const Choice& choice, std::string* error) {
    for (const Link& link : spec.links) {
        if (link.desktop && !choice.desktop) continue;
        detail::Shortcut shortcut;
        shortcut.path = detail::link_path(link, places);
        shortcut.target = join_path(places.install_dir, link.target);
        shortcut.arguments = detail::link_arguments(link, choice.game);
        shortcut.working_dir = places.install_dir;
        shortcut.icon = spec.icon_file.empty() ? shortcut.target : join_path(places.install_dir, spec.icon_file);
        shortcut.description = spec.display_name;
        if (shortcut.path.empty() || !make_dirs(parent_dir(shortcut.path)) || !detail::make_shortcut(shortcut))
            return fail(error, "Could not create the shortcut " + link.name + ".");
    }
    return true;
}

// Whether this folder may be the target at all.
bool allowed(const Spec& spec, const std::string& dir, const std::string& game, std::string* error) {
    if (!full_path(dir))
        return fail(error, "Choose a full folder path for the installation, for example C:\\Games\\" + spec.name + ".");
    if (spec.uninstaller.empty()) return fail(error, "The setup has no name for its uninstaller.");
    // The files of the game may have the names of ours, and uninstall would delete them.
    if (detail::same_file(dir, game))
        return fail(error, "Choose another folder: " + dir + " is the folder of the game itself.");
    std::string reason;
    if (spec.refuse_target && spec.refuse_target(dir, &reason))
        return fail(error, reason.empty() ? "Choose another folder than " + dir + "." : reason);
    return true;
}

// Everything but the hook of the game.
bool write_all(const Spec& spec, const Places& places, const Choice& choice, const Payload& payload,
               std::string* error) {
    const std::string& dir = places.install_dir;
    if (!make_dirs(dir)) return fail(error, "Could not create the folder " + dir + ".");
    if (!write_programs(spec, dir, payload, error)) return false;
    if (!detail::write_apps_entry(spec, places, choice.game))
        return fail(error, "Could not write the entry for the list of installed programs.");
    if (!choice.game.empty())
        for (const Remember& remember : spec.remember)
            if (!remember_game(remember, dir, choice.game))
                return fail(error, "Could not write the game folder to " + join_path(dir, remember.file) + ".");
    return make_links(spec, places, choice, error);
}

bool run_hook(const Spec& spec, const Places& places, const Choice& choice, const Progress& progress,
              std::string* error) {
    return !spec.after_install || spec.after_install(places, choice, progress, error);
}

}  // namespace

bool install(const Spec& spec, const Places& places, const Choice& choice, const Payload& payload, std::string* error,
             const Progress& progress) {
    if (!allowed(spec, places.install_dir, choice.game, error)) return false;
    // The hook may call both without a look whether they are there.
    Progress live{[](uint64_t, uint64_t, const std::string&) {}, [] { return false; }};
    if (!spec.long_step)
        return write_all(spec, places, choice, payload, error) && run_hook(spec, places, choice, live, error);
    if (progress.report) live.report = progress.report;
    if (progress.cancelled) live.cancelled = progress.cancelled;

    detail::Rollback before(spec, places);
    if (!before.remember(error)) return false;
    bool ok = write_all(spec, places, choice, payload, error);
    const bool hook_runs = ok && !live.cancelled();
    if (hook_runs) ok = run_hook(spec, places, choice, live, error);
    // Also when the hook did not look: whoever pressed Cancel does not want an installation.
    const bool cancelled = live.cancelled();
    if (ok && !cancelled) return true;
    if (cancelled) fail(error, "The installation was cancelled.");
    if (!before.undo(hook_runs) && error)
        *error += " Not everything could be put back as it was, please install again.";
    return false;
}

bool uninstall(const Spec& spec, const Places& places, bool* own_copy_left, std::string* error) {
    if (own_copy_left) *own_copy_left = false;
    const std::string& dir = places.install_dir;
    if (!full_path(dir)) return fail(error, "The folder of the installation is unknown.");
    std::vector<std::string> files;
    files.reserve(spec.files.size() + spec.remove.size() + 1);
    for (const File& file : spec.files) files.push_back(join_path(dir, file.name));
    for (const std::string& name : spec.remove) files.push_back(join_path(dir, name));
    const std::string uninstaller = join_path(dir, spec.uninstaller);
    const bool runs_installed = detail::same_file(detail::running_exe(), uninstaller);
    if (!runs_installed && !spec.uninstaller.empty()) files.push_back(uninstaller);
    // Before anything is gone: the player closes the game and tries again with a whole installation.
    for (const std::string& path : files)
        if (!detail::can_replace(path)) return fail_in_use(error, path);

    for (const Link& link : spec.links) {
        const std::string path = detail::link_path(link, places);
        if (!path.empty() && !remove_file(path)) return fail(error, "Could not remove " + path + ".");
    }
    if (!spec.menu_folder.empty()) remove_dir(places.menu_dir);
    for (const std::string& path : files)
        if (!remove_file(path)) return fail_in_use(error, path);
    if (!places.test_root.empty()) {
        remove_dir(detail::test_menu_dir(places.test_root));
        remove_dir(places.desktop_dir);
    }
    if (!detail::remove_apps_entry(places))
        return fail(error, "Could not remove the entry from the list of installed programs.");
    if (spec.after_uninstall) spec.after_uninstall(places);
    // After the hook: it may take away folders of its own in there.
    if (!runs_installed) remove_dir(dir);
    if (own_copy_left) *own_copy_left = runs_installed;
    return true;
}

}  // namespace re::setup
