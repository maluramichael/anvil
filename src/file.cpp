// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

#include <algorithm>
#include <cstdio>

#include "re/file.h"
#include "re/strings.h"
#include "win_text.h"

namespace re {
namespace {

using detail::open_file;
#ifdef _WIN32
using detail::narrow;
using detail::widen;
constexpr char kSeparator = '\\';
#else
constexpr char kSeparator = '/';
#endif

bool is_separator(char c) {
    return c == '/' || c == kSeparator;
}

bool is_absolute(const std::string& p) {
    return (!p.empty() && is_separator(p[0])) || (p.size() > 1 && p[1] == ':' && kSeparator == '\\');
}

}  // namespace

std::string join_path(const std::string& dir, const std::string& name) {
    if (dir.empty() || is_absolute(name)) return name;
    if (name.empty()) return dir;
    return is_separator(dir.back()) ? dir + name : dir + kSeparator + name;
}

std::string parent_dir(const std::string& path) {
    size_t i = path.size();
    while (i > 0 && !is_separator(path[i - 1])) --i;
    if (i == 0) return std::string();
    // Keep the root ("/" and "C:\"), drop the separator otherwise.
    return (i == 1 || (i == 3 && path[1] == ':')) ? path.substr(0, i) : path.substr(0, i - 1);
}

std::string file_name(const std::string& path) {
    size_t i = path.size();
    while (i > 0 && !is_separator(path[i - 1])) --i;
    return path.substr(i);
}

bool file_exists(const std::string& path) {
#ifdef _WIN32
    const DWORD a = GetFileAttributesW(widen(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st = {};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
#endif
}

bool dir_exists(const std::string& path) {
#ifdef _WIN32
    const DWORD a = GetFileAttributesW(widen(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st = {};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

uint64_t file_size(const std::string& path) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA d = {};
    if (!GetFileAttributesExW(widen(path).c_str(), GetFileExInfoStandard, &d)) return 0;
    return (static_cast<uint64_t>(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
#else
    struct stat st = {};
    return stat(path.c_str(), &st) == 0 ? static_cast<uint64_t>(st.st_size) : 0;
#endif
}

bool read_range(const std::string& path, uint64_t offset, size_t size, std::string* out) {
    FILE* f = open_file(path, "rb");
    if (!f) return false;
#ifdef _WIN32
    bool ok = _fseeki64(f, static_cast<long long>(offset), SEEK_SET) == 0;
#else
    bool ok = fseeko(f, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
    out->resize(size);
    if (ok && size) ok = std::fread(&(*out)[0], 1, size, f) == size;
    std::fclose(f);
    return ok;
}

bool read_file(const std::string& path, std::string* out) {
    if (!file_exists(path)) return false;
    return read_range(path, 0, static_cast<size_t>(file_size(path)), out);
}

bool make_dirs(const std::string& dir) {
    if (dir.empty() || dir_exists(dir)) return true;
    const std::string parent = parent_dir(dir);
    if (!parent.empty() && parent != dir) make_dirs(parent);
#ifdef _WIN32
    CreateDirectoryW(widen(dir).c_str(), nullptr);
#else
    mkdir(dir.c_str(), 0755);
#endif
    return dir_exists(dir);
}

namespace {

bool write_bytes(const std::string& path, const void* data, size_t size) {
    if (!make_dirs(parent_dir(path))) return false;
    const std::string temp = path + ".tmp";
    FILE* f = open_file(temp, "wb");
    if (!f) return false;
    bool ok = size == 0 || std::fwrite(data, 1, size, f) == size;
    ok = std::fclose(f) == 0 && ok;
#ifdef _WIN32
    ok = ok &&
         MoveFileExW(widen(temp).c_str(), widen(path).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok) DeleteFileW(widen(temp).c_str());
#else
    ok = ok && std::rename(temp.c_str(), path.c_str()) == 0;
    if (!ok) std::remove(temp.c_str());
#endif
    return ok;
}

}  // namespace

bool write_file(const std::string& path, const std::string& data) {
    return write_bytes(path, data.data(), data.size());
}

bool write_file(const std::string& path, const std::vector<uint8_t>& data) {
    return write_bytes(path, data.data(), data.size());
}

std::vector<std::string> list_dir(const std::string& dir, bool folders) {
    std::vector<std::string> out;
#ifdef _WIN32
    WIN32_FIND_DATAW d = {};
    const HANDLE h = FindFirstFileW(widen(join_path(dir, "*")).c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        const std::string name = narrow(d.cFileName);
        const bool is_dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (name != "." && name != ".." && is_dir == folders) out.push_back(name);
    } while (FindNextFileW(h, &d));
    FindClose(h);
#else
    DIR* h = opendir(dir.c_str());
    if (!h) return out;
    while (const dirent* e = readdir(h)) {
        const std::string name = e->d_name;
        if (name != "." && name != ".." && dir_exists(join_path(dir, name)) == folders) out.push_back(name);
    }
    closedir(h);
#endif
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    return out;
}

std::string find_nocase(const std::string& dir, const std::string& relative) {
    std::string at = dir;
    size_t pos = 0;
    while (pos < relative.size()) {
        size_t end = relative.find('/', pos);
        if (end == std::string::npos) end = relative.size();
        const std::string part = relative.substr(pos, end - pos);
        pos = end + 1;
        if (part.empty()) continue;
        std::string next = join_path(at, part);
        if (!file_exists(next) && !dir_exists(next)) {
            next.clear();
            for (const bool folders : {false, true})
                for (const std::string& name : list_dir(at, folders))
                    if (next.empty() && iequals(name, part)) next = join_path(at, name);
            if (next.empty()) return next;
        }
        at = next;
    }
    return dir_exists(at) || file_exists(at) ? at : std::string();
}

std::string missing_file(const std::string& dir, const std::vector<std::string>& files) {
    for (const std::string& f : files) {
        const std::string path = find_nocase(dir, f);
        if (path.empty() || file_size(path) == 0) return f;
    }
    return std::string();
}

std::string executable_dir() {
#ifdef _WIN32
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, &buf[0], static_cast<DWORD>(buf.size()));
        if (n == 0) return std::string();
        if (n < buf.size()) return parent_dir(narrow(buf.substr(0, n)));
        buf.resize(buf.size() * 2);
    }
#elif defined(__APPLE__)
    char buf[4096];
    uint32_t size = sizeof(buf);
    return _NSGetExecutablePath(buf, &size) == 0 ? parent_dir(buf) : std::string();
#else
    char buf[4096];
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf));
    return n > 0 ? parent_dir(std::string(buf, static_cast<size_t>(n))) : std::string();
#endif
}

bool to_ansi(const std::string& utf8, std::string* out) {
#ifdef _WIN32
    if (GetACP() != CP_UTF8) {
        const std::wstring w = widen(utf8);
        BOOL lossy = FALSE;
        out->clear();
        if (w.empty()) return true;
        const int n = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w.data(), static_cast<int>(w.size()), nullptr,
                                          0, nullptr, &lossy);
        out->resize(static_cast<size_t>(n));
        WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w.data(), static_cast<int>(w.size()), &(*out)[0], n, nullptr,
                            &lossy);
        return !lossy;
    }
#endif
    *out = utf8;
    return true;
}

std::string from_ansi(const std::string& bytes) {
#ifdef _WIN32
    return narrow(widen(bytes, CP_ACP));
#else
    return bytes;
#endif
}

}  // namespace re
