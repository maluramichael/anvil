// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Private to anvil: UTF-8 paths and environment on Win32 (wide functions, so folder names outside the ANSI code page
// work).
#pragma once
#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdio>
#include <cstdlib>
#include <string>

namespace re::detail {

#ifdef _WIN32
inline std::wstring widen(const std::string& s, UINT cp = CP_UTF8) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

inline std::string narrow(const std::wstring& w, UINT cp = CP_UTF8) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}
#endif

// fopen with a UTF-8 path.
inline FILE* open_file(const std::string& path, const char* mode) {
#ifdef _WIN32
    return _wfopen(widen(path).c_str(), widen(mode).c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

// getenv in UTF-8, "" if the variable is not set.
inline std::string env_value(const std::string& name) {
#ifdef _WIN32
    const wchar_t* v = _wgetenv(widen(name).c_str());
    return v ? narrow(v) : std::string();
#else
    const char* v = std::getenv(name.c_str());
    return v ? v : std::string();
#endif
}

}  // namespace re::detail
