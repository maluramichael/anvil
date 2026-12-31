// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>

#include "re/launcher/command.h"
#include "re/launcher/system.h"
#include "re/os.h"

#include "../win_text.h"

namespace re::launcher {
namespace {

#ifdef _WIN32
using re::detail::narrow;
using re::detail::widen;

std::string system_error(DWORD code) {
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   code, 0, reinterpret_cast<LPWSTR>(&text), 0, nullptr);
    std::string out = text ? trim(narrow(text)) : std::string();
    if (text) LocalFree(text);
    return out + " (error " + std::to_string(code) + ")";
}

// Until the process ends, with what it writes to read_end (if any); it is killed after timeout_ms (0: never).
void wait_for(HANDLE process, HANDLE read_end, int timeout_ms, RunResult* result) {
    const DWORD start = GetTickCount();
    const auto drain = [&]() {
        DWORD available = 0;
        while (read_end && PeekNamedPipe(read_end, nullptr, 0, nullptr, &available, nullptr) && available) {
            char buf[4096];
            DWORD got = 0;
            if (!ReadFile(read_end, buf, std::min<DWORD>(available, sizeof(buf)), &got, nullptr) || !got) break;
            result->output.append(buf, got);
        }
    };
    while (WaitForSingleObject(process, 10) == WAIT_TIMEOUT) {
        drain();
        if (timeout_ms > 0 && GetTickCount() - start > static_cast<DWORD>(timeout_ms)) {
            result->timed_out = true;
            TerminateProcess(process, 1);
            WaitForSingleObject(process, 5000);
            break;
        }
    }
    drain();
    DWORD exit_code = 0;
    if (GetExitCodeProcess(process, &exit_code)) result->exit_code = static_cast<int>(exit_code);
}

// Takes the handle over.
std::function<std::optional<int>()> watch_process(HANDLE handle) {
    const std::shared_ptr<void> process(handle, [](HANDLE h) { CloseHandle(h); });
    return [process]() -> std::optional<int> {
        DWORD exit_code = 0;
        if (WaitForSingleObject(process.get(), 0) != WAIT_OBJECT_0) return std::nullopt;
        return GetExitCodeProcess(process.get(), &exit_code) ? static_cast<int>(exit_code) : -1;
    };
}
#else
// In the child after fork: becomes r.exe, or writes errno to failed and ends.
[[noreturn]] void exec_child(const Run& r, const int out[2], const int failed[2]) {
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

// Until the child ends, with what it writes to out (with r.capture); it is killed after r.timeout_ms (0: never).
void wait_for(pid_t pid, int out, const Run& r, RunResult* result) {
    if (r.capture) fcntl(out, F_SETFL, O_NONBLOCK);
    const auto drain = [&]() {
        char buf[4096];
        ssize_t n = 0;
        while (r.capture && (n = read(out, buf, sizeof(buf))) > 0) result->output.append(buf, static_cast<size_t>(n));
    };
    int status = 0, waited_ms = 0;
    while (waitpid(pid, &status, WNOHANG) == 0) {
        drain();
        const timespec nap = {0, 10 * 1000 * 1000};
        nanosleep(&nap, nullptr);
        waited_ms += 10;
        if (r.timeout_ms > 0 && waited_ms > r.timeout_ms) {
            result->timed_out = true;
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            break;
        }
    }
    drain();
    if (WIFEXITED(status)) result->exit_code = WEXITSTATUS(status);
}
#endif

}  // namespace

std::vector<std::string> process_arguments(int argc, char** argv) {
    re::set_command_line(argc, argv);
    return re::command_line();
}

std::string env_value(const std::string& name) {
    return re::detail::env_value(name);
}

void set_env(const std::string& name, const std::string& value) {
#ifdef _WIN32
    _wputenv_s(widen(name).c_str(), widen(value).c_str());  // the CRT copy and the block of the process
#else
    setenv(name.c_str(), value.c_str(), 1);
#endif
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
    if (r.wait || r.capture) wait_for(pi.hProcess, read_end, r.timeout_ms, &result);
    CloseHandle(pi.hThread);
    if (r.watch && !r.wait && !r.capture)
        result.ended = watch_process(pi.hProcess);
    else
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
    // ponytail: a program that is not waited for stays a zombie until the launcher ends, which is soon after Play.
    const pid_t pid = fork();
    if (pid == 0) exec_child(r, out, failed);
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
    if (result.started && (r.wait || r.capture)) wait_for(pid, out[0], r, &result);
    if (r.capture) close(out[0]);
    if (result.started && r.watch && !r.wait && !r.capture) {
        // The system hands out the status only once, so it is kept.
        result.ended = [pid, code = std::optional<int>()]() mutable {
            int status = 0;
            if (!code && waitpid(pid, &status, WNOHANG) == pid) code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
            return code;
        };
    }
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
