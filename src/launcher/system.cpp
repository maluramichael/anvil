// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "re/launcher/command.h"
#include "re/launcher/system.h"

namespace re::launcher {
namespace {

#ifdef _WIN32
constexpr char kSeparator = '\\';

std::wstring widen(const std::string& s, UINT cp = CP_UTF8) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string narrow(const std::wstring& w, UINT cp = CP_UTF8) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

std::string system_error(DWORD code) {
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   code, 0, reinterpret_cast<LPWSTR>(&text), 0, nullptr);
    std::string out = text ? trim(narrow(text)) : std::string();
    if (text) LocalFree(text);
    return out + " (error " + std::to_string(code) + ")";
}

FILE* open_file(const std::string& path, const wchar_t* mode) {
    return _wfopen(widen(path).c_str(), mode);
}
#else
constexpr char kSeparator = '/';

FILE* open_file(const std::string& path, const char* mode) {
    return std::fopen(path.c_str(), mode);
}
#endif

#ifdef _WIN32
#define RE_MODE(m) L##m
#else
#define RE_MODE(m) m
#endif

bool is_separator(char c) {
    return c == '/' || c == kSeparator;
}

bool is_absolute(const std::string& p) {
    return (!p.empty() && is_separator(p[0])) || (p.size() > 1 && p[1] == ':' && kSeparator == '\\');
}

}  // namespace

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (a < b && space(s[a])) ++a;
    while (b > a && space(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

bool iequals(const std::string& a, const std::string& b) {
    return a.size() == b.size() && lower(a) == lower(b);
}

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
    FILE* f = open_file(path, RE_MODE("rb"));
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

bool write_file(const std::string& path, const std::string& data) {
    if (!make_dirs(parent_dir(path))) return false;
    const std::string temp = path + ".new";
    FILE* f = open_file(temp, RE_MODE("wb"));
    if (!f) return false;
    bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fclose(f) == 0 && ok;
#ifdef _WIN32
    ok = ok && MoveFileExW(widen(temp).c_str(), widen(path).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    if (!ok) DeleteFileW(widen(temp).c_str());
#else
    ok = ok && std::rename(temp.c_str(), path.c_str()) == 0;
    if (!ok) std::remove(temp.c_str());
#endif
    return ok;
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

std::vector<std::string> process_arguments(int argc, char** argv) {
    std::vector<std::string> out;
#ifdef _WIN32
    (void)argc;
    (void)argv;
    int n = 0;
    wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!w) return out;
    for (int i = 1; i < n; ++i) out.push_back(narrow(w[i]));
    LocalFree(w);
#else
    for (int i = 1; i < argc; ++i) out.emplace_back(argv[i]);
#endif
    return out;
}

std::string env_value(const std::string& name) {
#ifdef _WIN32
    const wchar_t* v = _wgetenv(widen(name).c_str());
    return v ? narrow(v) : std::string();
#else
    const char* v = std::getenv(name.c_str());
    return v ? v : std::string();
#endif
}

void set_env(const std::string& name, const std::string& value) {
#ifdef _WIN32
    _wputenv_s(widen(name).c_str(), widen(value).c_str());  // the CRT copy and the block of the process
#else
    setenv(name.c_str(), value.c_str(), 1);
#endif
}

std::string user_dir(const std::string& app) {
#ifdef _WIN32
    const std::string base = env_value("APPDATA");
#elif defined(__APPLE__)
    const std::string base = join_path(env_value("HOME"), "Library/Application Support");
#else
    std::string base = env_value("XDG_CONFIG_HOME");
    if (base.empty()) base = join_path(env_value("HOME"), ".config");
#endif
    return join_path(base, app);
}

std::string system_language() {
#ifdef _WIN32
    wchar_t code[9] = {};
    GetLocaleInfoW(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), LOCALE_SISO639LANGNAME, code, 9);
    const std::string s = narrow(code);
#else
    std::string s = env_value("LC_ALL");
    if (s.empty()) s = env_value("LC_MESSAGES");
    if (s.empty()) s = env_value("LANG");
#endif
    return s.size() >= 2 && s != "POSIX" ? lower(s.substr(0, 2)) : "en";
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

#ifdef _WIN32
RunResult run(const Run& r) {
    RunResult result;
    std::wstring line = widen(quote_argument(r.exe));
    if (!r.args.empty()) line += L' ' + widen(join_command_line(r.args));

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    HANDLE read_end = nullptr, write_end = nullptr;
    BOOL inherit = FALSE;
    if (r.capture) {
        SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
        if (!CreatePipe(&read_end, &write_end, &sa, 0)) {
            result.error = system_error(GetLastError());
            return result;
        }
        SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = si.hStdError = write_end;
        inherit = TRUE;
    } else if (r.inherit_output) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        inherit = TRUE;
    }
    const std::wstring dir = widen(r.dir);
    // CREATE_NO_WINDOW: no console window beside a console engine; a window of the engine itself is not affected.
    const BOOL ok = CreateProcessW(widen(r.exe).c_str(), &line[0], nullptr, nullptr, inherit, CREATE_NO_WINDOW, nullptr,
                                   dir.empty() ? nullptr : dir.c_str(), &si, &pi);
    const DWORD code = GetLastError();
    if (write_end) CloseHandle(write_end);
    if (!ok) {
        result.error = system_error(code);
        if (read_end) CloseHandle(read_end);
        return result;
    }
    result.started = true;
    if (r.wait || r.capture) {
        const DWORD start = GetTickCount();
        const auto drain = [&]() {
            DWORD available = 0;
            while (read_end && PeekNamedPipe(read_end, nullptr, 0, nullptr, &available, nullptr) && available) {
                char buf[4096];
                DWORD got = 0;
                if (!ReadFile(read_end, buf, std::min<DWORD>(available, sizeof(buf)), &got, nullptr) || !got) break;
                result.output.append(buf, got);
            }
        };
        while (WaitForSingleObject(pi.hProcess, 10) == WAIT_TIMEOUT) {
            drain();
            if (r.timeout_ms > 0 && GetTickCount() - start > static_cast<DWORD>(r.timeout_ms)) {
                result.timed_out = true;
                TerminateProcess(pi.hProcess, 1);
                WaitForSingleObject(pi.hProcess, 5000);
                break;
            }
        }
        drain();
        DWORD exit_code = 0;
        if (GetExitCodeProcess(pi.hProcess, &exit_code)) result.exit_code = static_cast<int>(exit_code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (read_end) CloseHandle(read_end);
    return result;
}

bool open_path(const std::string& path_or_url) {
    return reinterpret_cast<INT_PTR>(
               ShellExecuteW(nullptr, L"open", widen(path_or_url).c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

std::string registry_value(bool machine, const std::string& key, const std::string& name) {
    for (const REGSAM view : {KEY_WOW64_32KEY, KEY_WOW64_64KEY}) {
        HKEY h = nullptr;
        if (RegOpenKeyExW(machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, widen(key).c_str(), 0,
                          KEY_QUERY_VALUE | view, &h) != ERROR_SUCCESS)
            continue;
        wchar_t buf[1024] = {};
        DWORD size = sizeof(buf) - sizeof(wchar_t), type = 0;
        const LONG got = RegQueryValueExW(h, widen(name).c_str(), nullptr, &type, reinterpret_cast<BYTE*>(buf), &size);
        RegCloseKey(h);
        if (got == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0]) return narrow(buf);
    }
    return std::string();
}
#else
RunResult run(const Run& r) {
    RunResult result;
    int failed[2] = {-1, -1}, out[2] = {-1, -1};
    if (pipe(failed) != 0 || (r.capture && pipe(out) != 0)) {
        result.error = std::strerror(errno);
        return result;
    }
    fcntl(failed[1], F_SETFD, FD_CLOEXEC);  // closes by itself when exec works
    // ponytail: a program that is not waited for stays a zombie until the launcher ends, which is right after Play.
    const pid_t pid = fork();
    if (pid == 0) {
        std::vector<std::string> all = r.args;
        all.insert(all.begin(), r.exe);
        std::vector<char*> argv;
        argv.reserve(all.size() + 1);
        for (std::string& a : all) argv.push_back(&a[0]);
        argv.push_back(nullptr);
        if (r.capture) {
            dup2(out[1], STDOUT_FILENO);
            dup2(out[1], STDERR_FILENO);
            close(out[0]);
            close(out[1]);
        }
        close(failed[0]);
        if (r.dir.empty() || chdir(r.dir.c_str()) == 0) execv(r.exe.c_str(), argv.data());
        const int code = errno;
        const ssize_t ignored = write(failed[1], &code, sizeof(code));
        (void)ignored;
        _exit(127);
    }
    close(failed[1]);
    if (r.capture) close(out[1]);
    int code = 0;
    if (pid < 0) {
        result.error = std::strerror(errno);
    } else if (read(failed[0], &code, sizeof(code)) == sizeof(code)) {
        result.error = std::strerror(code);
        waitpid(pid, nullptr, 0);
    } else {
        result.started = true;
    }
    close(failed[0]);
    if (result.started && (r.wait || r.capture)) {
        if (r.capture) fcntl(out[0], F_SETFL, O_NONBLOCK);
        const auto drain = [&]() {
            char buf[4096];
            ssize_t n = 0;
            while (r.capture && (n = read(out[0], buf, sizeof(buf))) > 0)
                result.output.append(buf, static_cast<size_t>(n));
        };
        int status = 0, waited_ms = 0;
        while (waitpid(pid, &status, WNOHANG) == 0) {
            drain();
            const timespec nap = {0, 10 * 1000 * 1000};
            nanosleep(&nap, nullptr);
            waited_ms += 10;
            if (r.timeout_ms > 0 && waited_ms > r.timeout_ms) {
                result.timed_out = true;
                kill(pid, SIGKILL);
                waitpid(pid, &status, 0);
                break;
            }
        }
        drain();
        if (WIFEXITED(status)) result.exit_code = WEXITSTATUS(status);
    }
    if (r.capture) close(out[0]);
    return result;
}

bool open_path(const std::string& path_or_url) {
    Run r;
#ifdef __APPLE__
    r.exe = "/usr/bin/open";
#else
    r.exe = "/usr/bin/xdg-open";
#endif
    r.args = {path_or_url};
    return run(r).started;
}

std::string registry_value(bool, const std::string&, const std::string&) {
    return std::string();
}
#endif

std::string gog_path(const std::string& product_id) {
    return registry_value(true, "SOFTWARE\\GOG.com\\Games\\" + product_id, "path");
}

std::string setup_entry(const std::string& app, const std::string& value) {
    return registry_value(false, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + app, value);
}

std::vector<std::string> parse_steam_libraries(const std::string& vdf) {
    std::vector<std::string> out;
    size_t pos = 0;
    while ((pos = vdf.find("\"path\"", pos)) != std::string::npos) {
        const size_t open = vdf.find('"', pos + 6);
        if (open == std::string::npos) break;
        std::string path;
        size_t i = open + 1;
        for (; i < vdf.size() && vdf[i] != '"'; ++i) {
            if (vdf[i] == '\\' && i + 1 < vdf.size()) ++i;
            path += vdf[i];
        }
        if (!path.empty()) out.push_back(path);
        pos = i;
    }
    return out;
}

std::vector<std::string> steam_libraries() {
    std::vector<std::string> roots;
#ifdef _WIN32
    roots.push_back(registry_value(false, "Software\\Valve\\Steam", "SteamPath"));
#else
    for (const char* sub : {".steam/steam", ".local/share/Steam", "Library/Application Support/Steam"})
        roots.push_back(join_path(env_value("HOME"), sub));
#endif
    std::vector<std::string> out;
    const auto add = [&out](const std::string& dir) {
        if (!dir_exists(dir)) return;
        for (const std::string& have : out)
            if (iequals(have, dir)) return;
        out.push_back(dir);
    };
    for (const std::string& root : roots) {
        if (root.empty()) continue;
        add(root);
        std::string vdf;
        if (read_file(join_path(root, "steamapps/libraryfolders.vdf"), &vdf))
            for (const std::string& lib : parse_steam_libraries(vdf)) add(lib);
    }
    return out;
}

std::string steam_game(const std::string& folder_name) {
    for (const std::string& lib : steam_libraries()) {
        const std::string dir = find_nocase(lib, "steamapps/common/" + folder_name);
        if (!dir.empty()) return dir;
    }
    return std::string();
}

}  // namespace re::launcher
