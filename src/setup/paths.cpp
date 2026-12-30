// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include <algorithm>
#include <string>

#include "parts.h"
#include "re/file.h"
#include "re/launcher/command.h"
#include "re/setup.h"
#include "re/sha256.h"
#include "re/strings.h"

namespace re::setup {
namespace {

using detail::clean_folder;
using launcher::quote_argument;

constexpr char kAppsKey[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall";

// "" if there is no base: nothing may end up relative to the root of the current drive.
std::string below(const std::string& base, const std::string& name) {
    return base.empty() || name.empty() ? base : base + '\\' + name;
}

bool lies_below(const std::string& path, const std::string& root) {
    return full_path(path) && path.size() > root.size() && path[root.size()] == '\\' &&
           iequals(path.substr(0, root.size()), root);
}

}  // namespace

bool full_path(const std::string& path) {
    const std::string p = lower(clean_folder(path));
    const bool drive = p.size() >= 3 && p[0] >= 'a' && p[0] <= 'z' && p[1] == ':' && p[2] == '\\';
    const bool network = p.compare(0, 2, "\\\\") == 0;
    if (!drive && !network) return false;
    const size_t start = drive ? 3 : 2;
    if (p.find_first_of("<>:\"|?*", start) != std::string::npos) return false;
    size_t parts = 0;
    for (size_t at = start; at < p.size();) {
        const size_t end = std::min(p.find('\\', at), p.size());
        const std::string part = p.substr(at, end - at);
        // Windows drops dots and spaces at the end of a name, so ". " is a relative part too.
        if (part.find_first_not_of(". ") == std::string::npos) return false;
        ++parts;
        at = end + 1;
    }
    return drive || parts >= 2;  // server and share
}

Places places_for(const Spec& spec, const std::string& dir, const std::string& test_root) {
    Places p;
    p.test_root = clean_folder(test_root);
    const bool test = !p.test_root.empty();
    if (test) {
        // A key for each folder: test runs of two checkouts must not remove each other's entry.
        const std::string id = lower(p.test_root);
        p.apps_key = below(below(detail::kTestKey, sha256_hex(id.data(), id.size()).substr(0, 16)), spec.name);
        p.menu_dir = below(detail::test_menu_dir(p.test_root), spec.menu_folder);
        p.desktop_dir = below(p.test_root, "desktop");
        p.install_dir = below(p.test_root, "app");
    } else {
        const detail::UserFolders user = detail::user_folders();
        p.apps_key = below(kAppsKey, spec.name);
        p.menu_dir = below(user.programs_menu, spec.menu_folder);
        p.desktop_dir = user.desktop;
        p.install_dir = below(user.local_data, "Programs\\" + spec.name);
    }
    const std::string chosen = clean_folder(dir);
    const std::string last = chosen.empty() ? clean_folder(detail::registry_text(p.apps_key, "InstallLocation")) : "";
    if (!chosen.empty() && (!test || lies_below(chosen, p.test_root))) p.install_dir = chosen;
    if (full_path(last) && (!test || lies_below(last, p.test_root))) p.install_dir = last;
    return p;
}

namespace detail {

std::string clean_folder(std::string path) {
    std::replace(path.begin(), path.end(), '/', '\\');
    while (path.size() > 3 && path.back() == '\\') path.pop_back();
    return path;
}

std::string link_arguments(const Link& link, const std::string& game) {
    const std::string mark = "{game}", value = quote_argument(game);
    std::string out = link.arguments;
    for (size_t at = 0; (at = out.find(mark, at)) != std::string::npos; at += value.size())
        out.replace(at, mark.size(), value);
    return out;
}

std::string uninstall_command(const std::string& uninstaller, const Places& places, bool silent) {
    std::string line = '"' + uninstaller + "\" /uninstall";
    if (!places.test_root.empty()) line += " /testroot " + quote_argument(places.test_root);
    return silent ? line + " /S" : line;
}

std::string test_menu_dir(const std::string& test_root) {
    return below(test_root, "startmenu");
}

std::string link_path(const Link& link, const Places& places) {
    const std::string& dir = link.desktop ? places.desktop_dir : places.menu_dir;
    return dir.empty() ? dir : join_path(dir, link.name + ".lnk");
}

#ifndef _WIN32
UserFolders user_folders() {
    return {};
}

std::string registry_text(const std::string&, const std::string&) {
    return {};
}
#endif

}  // namespace detail
}  // namespace re::setup
