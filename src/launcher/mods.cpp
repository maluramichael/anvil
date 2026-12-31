// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/launcher/mods.h"

#include <algorithm>
#include <map>

#include "re/launcher/system.h"
#include "re/launcher/zip.h"

namespace re::launcher {
namespace {

constexpr const char* kLoadOrder = "load_order.txt";
constexpr const char* kManifest = "mod.ini";

// Every file below dir as a '/' separated path.
void list_files(const std::string& dir, const std::string& prefix, std::vector<std::string>* out, int depth) {
    if (depth > 16) return;
    for (const std::string& name : list_dir(dir, false)) out->push_back(prefix + name);
    for (const std::string& name : list_dir(dir, true))
        list_files(join_path(dir, name), prefix + name + "/", out, depth + 1);
}

// A mod archive and the files to unpack from it, each with its path inside the mod folder.
struct Archive {
    Zip zip;
    std::vector<std::pair<const ZipEntry*, std::string>> files;
};

// One unsafe name rejects the whole archive before anything is written.
bool collect_files(Archive& a, std::string* error) {
    for (const ZipEntry& e : a.zip.entries()) {
        std::string clean;
        if (!safe_zip_path(e.name, &clean)) {
            *error = "Unsafe path in the archive: \"" + e.name + "\". Nothing was installed.";
            return false;
        }
        if (e.directory || e.symlink || lower(clean).compare(0, 9, "__macosx/") == 0) continue;
        a.files.emplace_back(&e, clean);
    }
    if (a.files.empty()) {
        *error = "The archive contains no files.";
        return false;
    }
    return true;
}

// All files below one folder: that is the mod folder, and it is taken off their paths. Else the name of the archive.
// "" if neither gives a safe name.
std::string mod_folder(Archive& a, const std::string& zip_path) {
    std::string top;
    bool common = true;
    for (const auto& file : a.files) {
        const size_t slash = file.second.find('/');
        const std::string first = slash == std::string::npos ? std::string() : file.second.substr(0, slash);
        common = common && !first.empty() && (top.empty() || iequals(top, first));
        if (top.empty()) top = first;
    }
    if (common) {
        for (auto& file : a.files) file.second = file.second.substr(top.size() + 1);
        return top;
    }
    std::string base = file_name(zip_path);
    const size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) base = base.substr(0, dot);
    std::string folder;
    if (!safe_zip_path(base, &folder)) folder.clear();
    return folder;
}

bool usable_folder(const std::string& folder) {
    return !folder.empty() && folder[0] != '.' && folder[0] != '#' && !iequals(folder, kLoadOrder);
}

// Unpack and check everything once, then write: a broken archive leaves nothing behind.
bool unpack(const Archive& a, const std::string& target, Progress* progress, InstallResult* res) {
    std::string data;
    const double steps = 2.0 * static_cast<double>(a.files.size());
    size_t step = 0;
    const auto report = [&](const std::string& name) {
        if (progress) progress->report(static_cast<double>(++step) / steps, name);
    };
    for (const auto& file : a.files) {
        if (progress && progress->cancelled()) {
            res->error = "Cancelled. Nothing was installed.";
            return false;
        }
        if (!a.zip.read(*file.first, &data, &res->error)) return false;
        report(file.second);
    }
    for (const auto& file : a.files) {
        if (!a.zip.read(*file.first, &data, &res->error)) return false;
        if (!write_file(join_path(target, file.second), data)) {
            res->error = "Could not write " + file.second + ".";
            return false;
        }
        ++res->files;
        report(file.second);
    }
    return true;
}

}  // namespace

Mod Mods::make(const std::string& folder, bool enabled) const {
    Mod m;
    m.folder = folder;
    m.dir = join_path(dir_, folder);
    m.enabled = enabled;
    m.exists = dir_exists(m.dir);
    std::string text;
    const std::string manifest = find_nocase(m.dir, kManifest);
    m.has_manifest = !manifest.empty() && read_file(manifest, &text);
    if (m.has_manifest) m.info = ModManifest::parse(text);
    if (m.info.name.empty()) m.info.name = file_name(folder);
    if (!m.exists) {
        m.problem = "Folder missing";
    } else if (!engine_version.empty() && !m.info.min_engine.empty() &&
               compare_versions(m.info.min_engine, engine_version) > 0) {
        m.problem = "Needs engine " + m.info.min_engine + " (this is " + engine_version + ")";
    } else if (!api_version.empty()) {
        m.problem = script_status_text(script_status(m.info.script, m.info.api, api_version), m.info.api, api_version);
    }
    return m;
}

int Mods::index_of(const std::string& folder) const {
    for (size_t i = 0; i < mods_.size(); ++i)
        if (iequals(mods_[i].folder, folder)) return static_cast<int>(i);
    return -1;
}

void Mods::scan(const std::string& dir) {
    const bool rescan = dir == dir_ && dirty();
    const std::vector<Mod> before = rescan ? mods_ : std::vector<Mod>();
    dir_ = dir;
    mods_.clear();
    std::string order;
    if (!dir_.empty()) read_file(join_path(dir_, kLoadOrder), &order);
    size_t pos = order.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    while (pos < order.size()) {
        size_t end = order.find('\n', pos);
        if (end == std::string::npos) end = order.size();
        std::string line = trim(order.substr(pos, end - pos));
        pos = end + 1;
        bool enabled = true;
        if (!line.empty() && line[0] == '#') {
            // A switched off mod only if exactly an existing folder follows the '#', else it is a comment.
            line = trim(line.substr(1));
            if (line.empty() || !dir_exists(join_path(dir_, line))) continue;
            enabled = false;
        }
        if (!line.empty() && index_of(line) < 0) mods_.push_back(make(line, enabled));
    }
    for (const std::string& name : list_dir(dir_, true))
        if (name[0] != '.' && index_of(name) < 0) mods_.push_back(make(name, false));
    saved_ = saved_state();
    if (!rescan) return;
    // Put the unsaved order and ticks back; new folders stay at the end.
    std::vector<Mod> merged;
    for (const Mod& old : before) {
        const int i = index_of(old.folder);
        if (i < 0) continue;
        merged.push_back(mods_[static_cast<size_t>(i)]);
        merged.back().enabled = old.enabled;
        mods_.erase(mods_.begin() + i);
    }
    merged.insert(merged.end(), mods_.begin(), mods_.end());
    mods_ = merged;
}

void Mods::enable(size_t index, bool on) {
    if (index < mods_.size()) mods_[index].enabled = on;
}

size_t Mods::move(size_t index, int delta) {
    const long long to = static_cast<long long>(index) + delta;
    if (index >= mods_.size() || to < 0 || to >= static_cast<long long>(mods_.size())) return index;
    const auto from = mods_.begin() + static_cast<std::ptrdiff_t>(index),
               dest = mods_.begin() + static_cast<std::ptrdiff_t>(to);
    if (delta < 0)
        std::rotate(dest, from, from + 1);  // the ones in between move down one
    else if (delta > 0)
        std::rotate(from, from + 1, dest + 1);
    return static_cast<size_t>(to);
}

std::string Mods::saved_state() const {
    std::string s;
    for (const Mod& m : mods_) s += (m.enabled ? "+" : "-") + m.folder + "\n";
    return s;
}

bool Mods::dirty() const {
    return saved_state() != saved_;
}

std::string Mods::load_order(const std::string& title) const {
    std::string text = "# " + title + " One mod folder per line, the top line wins.\n" +
                       "# Lines starting with '#' are skipped; \"# <folder>\" is a mod that is switched off.\n";
    for (const Mod& m : mods_) {
        if (m.enabled)
            text += m.folder + "\n";
        else if (m.exists)
            text += "# " + m.folder + "\n";
    }
    return text;
}

bool Mods::save(const std::string& title) {
    if (dir_.empty() || !write_file(join_path(dir_, kLoadOrder), load_order(title))) return false;
    saved_ = saved_state();
    return true;
}

std::vector<ModConflict> Mods::file_conflicts() const {
    std::vector<ModConflict> out;
    std::map<std::string, std::string> owner;  // file -> name of the winning mod
    for (const Mod& m : mods_) {
        if (!m.enabled || !m.exists) continue;
        std::vector<std::string> files;
        list_files(m.dir, std::string(), &files, 0);
        for (const std::string& f : files) {
            if (iequals(f, kManifest)) continue;
            const auto added = owner.emplace(lower(f), m.info.name);
            if (!added.second) out.push_back({f, added.first->second, m.info.name});
        }
    }
    return out;
}

InstallResult Mods::install(const std::string& zip_path, bool overwrite, Progress* progress) {
    InstallResult res;
    Archive a;
    if (!a.zip.open(zip_path, &res.error) || !collect_files(a, &res.error)) return res;
    res.folder = mod_folder(a, zip_path);
    if (!usable_folder(res.folder)) {
        res.error = "The mod folder name \"" + res.folder + "\" cannot be used.";
        return res;
    }
    const std::string target = join_path(dir_, res.folder);
    if ((dir_exists(target) || file_exists(target)) && !overwrite) {
        res.exists = true;
        res.error = "The mod folder \"" + res.folder + "\" already exists.";
        return res;
    }
    if (!unpack(a, target, progress, &res)) return res;

    const int at = index_of(res.folder);
    if (at >= 0) {
        mods_[static_cast<size_t>(at)] = make(mods_[static_cast<size_t>(at)].folder, true);
    } else {
        // Behind the last enabled mod: what was there keeps its priority.
        size_t pos = 0;
        for (size_t i = 0; i < mods_.size(); ++i)
            if (mods_[i].enabled) pos = i + 1;
        mods_.insert(mods_.begin() + static_cast<std::ptrdiff_t>(pos), make(res.folder, true));
    }
    res.ok = true;
    return res;
}

}  // namespace re::launcher
