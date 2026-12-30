// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include <windows.h>
#pragma warning(push)
#pragma warning(disable : 4091)  // a typedef without a name in the SDK 7.1A
#include <shlobj.h>
#pragma warning(pop)

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../win_text.h"
#include "com_scope.h"
#include "parts.h"
#include "re/com_ptr.h"
#include "re/file.h"
#include "re/setup.h"

namespace re::setup {
namespace detail {
namespace {

using re::detail::narrow;
using re::detail::widen;

constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

class FileHandle {
public:
    FileHandle(const std::string& path, DWORD access, DWORD flags)
        : handle_(CreateFileW(widen(path).c_str(), access, kShareAll, nullptr, OPEN_EXISTING, flags, nullptr)),
          error_(handle_ == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS) {}
    ~FileHandle() {
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
    }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;

    HANDLE get() const { return handle_; }
    DWORD error() const { return error_; }

private:
    HANDLE handle_;
    DWORD error_;
};

class RegistryKey {
public:
    RegistryKey() = default;
    ~RegistryKey() {
        if (key_) RegCloseKey(key_);
    }
    RegistryKey(const RegistryKey&) = delete;
    RegistryKey& operator=(const RegistryKey&) = delete;

    bool open(const std::string& name) {
        return RegOpenKeyExW(HKEY_CURRENT_USER, widen(name).c_str(), 0, KEY_READ, &key_) == ERROR_SUCCESS;
    }
    bool create(const std::string& name) {
        return RegCreateKeyExW(HKEY_CURRENT_USER, widen(name).c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key_,
                               nullptr) == ERROR_SUCCESS;
    }
    bool set(const std::string& name, const std::string& text) const {
        const std::wstring value = widen(text);
        return RegSetValueExW(key_, widen(name).c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                              static_cast<DWORD>(value.size() + 1) * DWORD{sizeof(wchar_t)}) == ERROR_SUCCESS;
    }
    bool set(const std::string& name, DWORD number) const {
        return RegSetValueExW(key_, widen(name).c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&number),
                              sizeof(number)) == ERROR_SUCCESS;
    }
    std::string text(const std::string& name) const {
        const std::wstring value = widen(name);
        DWORD type = 0, bytes = 0;
        if (RegQueryValueExW(key_, value.c_str(), nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS || type != REG_SZ)
            return {};
        std::wstring out(bytes / sizeof(wchar_t), L'\0');
        bytes = static_cast<DWORD>(out.size()) * DWORD{sizeof(wchar_t)};
        if (out.empty() || RegQueryValueExW(key_, value.c_str(), nullptr, nullptr, reinterpret_cast<BYTE*>(&out[0]),
                                            &bytes) != ERROR_SUCCESS)
            return {};
        return narrow(out.substr(0, out.find(L'\0')));
    }

    std::vector<RegistryValue> values() const {
        std::vector<RegistryValue> out;
        DWORD count = 0, name_size = 0, data_size = 0;
        if (RegQueryInfoKeyW(key_, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &count, &name_size, &data_size,
                             nullptr, nullptr) != ERROR_SUCCESS)
            return out;
        for (DWORD i = 0; i < count; ++i) {
            RegistryValue value;
            DWORD name_length = name_size + 1, bytes = data_size, type = 0;
            value.name.resize(name_length);
            value.data.resize(size_t{data_size} + 1);  // never empty: a null pointer asks for the size only
            if (RegEnumValueW(key_, i, &value.name[0], &name_length, nullptr, &type, value.data.data(), &bytes) !=
                ERROR_SUCCESS)
                continue;
            value.name.resize(name_length);
            value.data.resize(bytes);
            value.type = type;
            out.push_back(std::move(value));
        }
        return out;
    }
    bool set(const RegistryValue& value) const {
        return RegSetValueExW(key_, value.name.c_str(), 0, value.type, value.data.data(),
                              static_cast<DWORD>(value.data.size())) == ERROR_SUCCESS;
    }

private:
    HKEY key_ = nullptr;
};

std::string shell_folder(int csidl) {
    wchar_t path[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, csidl | CSIDL_FLAG_CREATE, nullptr, SHGFP_TYPE_CURRENT, path))) return {};
    return narrow(path);
}

bool delete_key(const std::string& name) {
    const LONG result = RegDeleteKeyW(HKEY_CURRENT_USER, widen(name).c_str());
    return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
}

}  // namespace

UserFolders user_folders() {
    return {shell_folder(CSIDL_LOCAL_APPDATA), shell_folder(CSIDL_PROGRAMS), shell_folder(CSIDL_DESKTOPDIRECTORY)};
}

std::string registry_text(const std::string& key, const std::string& name) {
    RegistryKey entry;
    return entry.open(key) ? entry.text(name) : std::string();
}

std::string running_exe() {
    std::wstring path(32768, L'\0');  // the longest path Windows has
    path.resize(GetModuleFileNameW(nullptr, &path[0], static_cast<DWORD>(path.size())));
    return narrow(path);
}

// Not by name: one file has several, in short form, through a link or a substituted drive.
bool same_file(const std::string& a, const std::string& b) {
    const FileHandle first(a, 0, FILE_FLAG_BACKUP_SEMANTICS), second(b, 0, FILE_FLAG_BACKUP_SEMANTICS);  // folders too
    BY_HANDLE_FILE_INFORMATION x = {}, y = {};
    return GetFileInformationByHandle(first.get(), &x) && GetFileInformationByHandle(second.get(), &y) &&
           x.dwVolumeSerialNumber == y.dwVolumeSerialNumber && x.nFileIndexHigh == y.nFileIndexHigh &&
           x.nFileIndexLow == y.nFileIndexLow;
}

bool make_writable(const std::string& path) {
    const std::wstring name = widen(path);
    const DWORD attributes = GetFileAttributesW(name.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_READONLY)) return true;
    return SetFileAttributesW(name.c_str(), attributes & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY)) != 0;
}

bool can_replace(const std::string& path) {
    if (!make_writable(path)) return false;
    // DELETE alone is granted for a running program, writing is not.
    const FileHandle file(path, GENERIC_WRITE | DELETE, FILE_ATTRIBUTE_NORMAL);
    return file.error() == ERROR_SUCCESS || file.error() == ERROR_FILE_NOT_FOUND ||
           file.error() == ERROR_PATH_NOT_FOUND;
}

bool make_shortcut(const Shortcut& shortcut) {
    const ComScope com;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                      reinterpret_cast<void**>(link.put()))) &&
           SUCCEEDED(link->SetPath(widen(shortcut.target).c_str())) &&
           SUCCEEDED(link->SetArguments(widen(shortcut.arguments).c_str())) &&
           SUCCEEDED(link->SetWorkingDirectory(widen(shortcut.working_dir).c_str())) &&
           SUCCEEDED(link->SetIconLocation(widen(shortcut.icon).c_str(), 0)) &&
           SUCCEEDED(link->SetDescription(widen(shortcut.description).c_str())) &&
           SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(file.put()))) &&
           SUCCEEDED(file->Save(widen(shortcut.path).c_str(), TRUE));
}

bool write_apps_entry(const Spec& spec, const Places& places, const std::string& game) {
    RegistryKey key;
    if (!key.create(places.apps_key)) return false;
    const std::string& dir = places.install_dir;
    const std::string uninstaller = join_path(dir, spec.uninstaller);
    const std::pair<const char*, std::string> texts[] = {
        {"DisplayName", spec.display_name},
        {"DisplayVersion", spec.version},
        {"Publisher", spec.publisher},
        {"DisplayIcon", join_path(dir, spec.icon_file.empty() ? spec.launcher : spec.icon_file)},
        {"InstallLocation", dir},
        {"UninstallString", uninstall_command(uninstaller, places, false)},
        {"QuietUninstallString", uninstall_command(uninstaller, places, true)},
    };
    for (const auto& [name, text] : texts)
        if (!key.set(name, text)) return false;
    for (const char* name : {"NoModify", "NoRepair"})
        if (!key.set(name, 1)) return false;
    return spec.game_value.empty() || game.empty() || key.set(spec.game_value, game);
}

bool remove_apps_entry(const Places& places) {
    if (!delete_key(places.apps_key)) return false;
    if (!places.test_root.empty()) {
        // The key of this test folder, then the shared one. Windows keeps a key that has others below it.
        delete_key(parent_dir(places.apps_key));
        delete_key(kTestKey);
    }
    return true;
}

std::optional<std::vector<RegistryValue>> read_apps_entry(const Places& places) {
    RegistryKey key;
    if (!key.open(places.apps_key)) return std::nullopt;
    return key.values();
}

bool restore_apps_entry(const Places& places, const std::optional<std::vector<RegistryValue>>& entry) {
    if (!remove_apps_entry(places)) return false;
    if (!entry) return true;
    RegistryKey key;
    if (!key.create(places.apps_key)) return false;
    bool ok = true;
    for (const RegistryValue& value : *entry) ok = key.set(value) && ok;
    return ok;
}

}  // namespace detail

void remove_own_copy(const Places& places) {
    const std::string self = detail::running_exe();
    if (!detail::same_file(parent_dir(self), places.install_dir)) return;
    // The paths go through the environment and are put in last (/v:on), so no character in them means anything to cmd.
    SetEnvironmentVariableW(L"ANVIL_SETUP_FILE", re::detail::widen(self).c_str());
    SetEnvironmentVariableW(L"ANVIL_SETUP_DIR", re::detail::widen(places.install_dir).c_str());
    std::wstring line =
        L"cmd.exe /d /v:on /c for /l %i in (1,1,600) do (ping -n 2 127.0.0.1 >nul & del /f /q \"!ANVIL_SETUP_FILE!\" & "
        L"if not exist \"!ANVIL_SETUP_FILE!\" (rd \"!ANVIL_SETUP_DIR!\" & exit))";
    // The system folder: cmd.exe from there and not from beside the setup, and a working folder that holds no other
    // one.
    wchar_t system[MAX_PATH] = {};
    if (!GetSystemDirectoryW(system, MAX_PATH)) return;
    const std::wstring cmd = std::wstring(system) + L"\\cmd.exe";
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (CreateProcessW(cmd.c_str(), &line[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, system, &startup,
                       &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

}  // namespace re::setup
