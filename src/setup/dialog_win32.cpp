// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "dialog.h"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#pragma warning(push)
#pragma warning(disable : 4091)  // a typedef without a name in the SDK 7.1A
#include <shlobj.h>
#pragma warning(pop)

#include <algorithm>
#include <string>

#include "../win_text.h"
#include "re/setup.h"

namespace re::setup::detail {
namespace {

using re::detail::narrow;
using re::detail::widen;

constexpr int kRowHeight = 18;  // in the units of the dialog, as all sizes in setup.rc

RECT in_pixels(HWND window, int x, int y, int width, int height) {
    RECT r = {x, y, x + width, y + height};
    MapDialogRect(window, &r);
    return r;
}

HWND add_control(HWND window, const wchar_t* type, const std::string& text, DWORD style, const RECT& r, int id) {
    const HWND control =
        CreateWindowExW(0, type, widen(text).c_str(), WS_CHILD | style, r.left, r.top, r.right - r.left,
                        r.bottom - r.top, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    SendMessageW(control, WM_SETFONT, static_cast<WPARAM>(SendMessageW(window, WM_GETFONT, 0, 0)), FALSE);
    return control;
}

void move_down(HWND window, int id, int pixels) {
    const HWND control = GetDlgItem(window, id);
    RECT r = {};
    GetWindowRect(control, &r);
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&r), 2);
    SetWindowPos(control, nullptr, r.left, r.top + pixels, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

}  // namespace

std::string browse_folder(HWND owner, const std::string& title) {
    const std::wstring text = widen(title);
    BROWSEINFOW info = {};
    info.hwndOwner = owner;
    info.lpszTitle = text.c_str();
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    const PIDLIST_ABSOLUTE chosen = SHBrowseForFolderW(&info);
    if (!chosen) return {};
    wchar_t path[MAX_PATH] = {};
    const bool ok = SHGetPathFromIDListW(chosen, path) != FALSE;
    CoTaskMemFree(chosen);
    return ok ? narrow(path) : std::string();
}

std::string browse_file(HWND owner, const std::string& title, const std::string& filter) {
    const std::wstring text = widen(title);
    // Windows wants a zero after each part and one more at the end, which c_str() has.
    std::wstring parts = widen(filter.empty() ? "All files|*.*" : filter) + L'|';
    std::replace(parts.begin(), parts.end(), L'|', L'\0');
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW info = {};
    info.lStructSize = sizeof(info);
    info.hwndOwner = owner;
    info.lpstrTitle = text.c_str();
    info.lpstrFilter = parts.c_str();
    info.lpstrFile = path;
    info.nMaxFile = MAX_PATH;
    info.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&info) ? narrow(path) : std::string();
}

void add_options(HWND window, const Spec& spec, const Choice& choice) {
    if (spec.options.empty()) return;
    HWND before = GetDlgItem(window, IDC_TARGET_BROWSE);  // the order of the controls is that of the Tab key
    const auto insert = [&](HWND control) {
        SetWindowPos(control, before, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        before = control;
    };
    for (size_t i = 0; i < spec.options.size(); ++i) {
        const Option& option = spec.options[i];
        const int y = 166 + static_cast<int>(i) * kRowHeight;
        insert(add_control(window, L"STATIC", option.label, WS_VISIBLE, in_pixels(window, 10, y + 2, 84, 10), -1));
        // The height is that of the open list.
        const HWND list = add_control(window, L"COMBOBOX", "", WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                                      in_pixels(window, 96, y, 136, 100), option_id(i));
        insert(list);
        const auto value = choice.extra.find(option.name);
        for (size_t at = 0; at < option.choices.size(); ++at) {
            SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(widen(option.choices[at].second).c_str()));
            if (value != choice.extra.end() && value->second == option.choices[at].first)
                SendMessageW(list, CB_SETCURSEL, at, 0);
        }
    }
    const int added = in_pixels(window, 0, 0, 0, static_cast<int>(spec.options.size()) * kRowHeight).bottom;
    for (const int id : {IDC_DESKTOP, IDC_UNINSTALL, IDOK, IDCANCEL}) move_down(window, id, added);
    RECT r = {};
    GetWindowRect(window, &r);
    SetWindowPos(window, nullptr, r.left, r.top - added / 2, r.right - r.left, r.bottom - r.top + added,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void read_options(HWND window, const Spec& spec, Choice* choice) {
    for (size_t i = 0; i < spec.options.size(); ++i) {
        const LRESULT at = SendDlgItemMessageW(window, option_id(i), CB_GETCURSEL, 0, 0);
        const auto& choices = spec.options[i].choices;
        if (at >= 0 && static_cast<size_t>(at) < choices.size())
            choice->extra[spec.options[i].name] = choices[static_cast<size_t>(at)].first;
    }
}

void add_progress_bar(HWND window, const Spec& spec) {
    const int y = 183 + static_cast<int>(spec.options.size()) * kRowHeight;
    add_control(window, PROGRESS_CLASSW, "", 0, in_pixels(window, 10, y, 280, 9), IDC_PROGRESS);
}

}  // namespace re::setup::detail
