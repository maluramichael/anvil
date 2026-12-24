// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The games were made for Windows and name their files in any upper and lower case ("Data/x.tga" for DATA\X.TGA).
// Linux does not forgive that: pass every path below the game folder through ci_path before opening it.
// Windows: the path comes back unchanged. macOS: its usual file system ignores case itself.
#pragma once
#ifndef _WIN32
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#endif
#include <string>

namespace re {

// The path as it is spelled on disk. Components that do not exist in any spelling stay as given, so a new file lands
// in the existing folder. Backslashes become slashes. If two entries differ only in case, an exact one wins, else the
// smallest name.
inline std::string ci_path(std::string path) {
#ifndef _WIN32
    std::replace(path.begin(), path.end(), '\\', '/');
    struct stat st;
    if (path.empty() || ::stat(path.c_str(), &st) == 0) return path;
    // Component by component: [begin, end) is the name, path[0, begin) is already spelled as on disk.
    for (size_t begin = 0; begin < path.size();) {
        const size_t end = std::min(path.find('/', begin), path.size());
        const std::string name = path.substr(begin, end - begin);
        if (!name.empty() && ::stat(path.substr(0, end).c_str(), &st) != 0) {
            DIR* dir = ::opendir(begin ? path.substr(0, begin).c_str() : ".");
            if (!dir) break;
            std::string found;
            while (const dirent* e = ::readdir(dir)) {
                if (::strcasecmp(e->d_name, name.c_str()) != 0) continue;
                if (found.empty() || found.compare(e->d_name) > 0) found = e->d_name;
            }
            ::closedir(dir);
            if (found.empty()) break;
            path.replace(begin, end - begin, found);
        }
        begin = end + 1;
    }
#endif
    return path;
}

}  // namespace re
