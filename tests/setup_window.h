// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// For the tests of the setup program: finds its window from the outside, reads and presses its controls. Windows only.
#pragma once
#include <windows.h>

#include <functional>
#include <string>

#include "../src/setup/resource.h"
#include "../src/win_text.h"
#include "re/clock.h"

namespace re::test_setup {

inline bool wait_for(double seconds, const std::function<bool()>& done) {
    const double start = re::now_seconds();
    while (!done())
        if (re::now_seconds() - start > seconds)
            return false;
        else
            re::sleep_ms(20);
    return true;
}

inline std::string item_text(HWND window, int id) {
    wchar_t text[1024] = {};
    SendDlgItemMessageW(window, id, WM_GETTEXT, 1024, reinterpret_cast<LPARAM>(text));
    return re::detail::narrow(text);
}

inline void set_item_text(HWND window, int id, const std::string& text) {
    SendDlgItemMessageW(window, id, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(re::detail::widen(text).c_str()));
}

struct Search {
    std::string target;
    HWND found;
};

inline BOOL CALLBACK is_setup_window(HWND window, LPARAM param) {
    auto* search = reinterpret_cast<Search*>(param);
    wchar_t name[16] = {};
    // Only the windows of a setup are asked for their text: another program may be busy and never answer.
    if (!GetClassNameW(window, name, 16) || std::wstring(name) != L"#32770" || !GetDlgItem(window, IDC_TARGET_BROWSE))
        return TRUE;
    if (item_text(window, IDC_TARGET) != search->target) return TRUE;
    search->found = window;
    return FALSE;
}

// The window whose target folder is this one: another checkout may test at the same time.
inline HWND setup_window(const std::string& target) {
    Search search = {target, nullptr};
    wait_for(30, [&] {
        EnumWindows(is_setup_window, reinterpret_cast<LPARAM>(&search));
        return search.found != nullptr;
    });
    return search.found;
}

// A setup that hangs would keep its exe open, and the next build could not write it.
inline void end_process(DWORD id) {
    const HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, id);
    if (!process) return;
    TerminateProcess(process, 1);
    CloseHandle(process);
}

inline bool enabled(HWND window, int id) {
    return IsWindowEnabled(GetDlgItem(window, id)) != FALSE;
}

}  // namespace re::test_setup
