// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The launcher window on Windows (XP and up): plain Win32 and GDI, system dialogs, XInput if the system has it.
#ifndef NOMINMAX  // a game may include this library with any flags
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <windowsx.h>
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4091)  // shlobj.h of the SDK 7.1A (v141_xp)
#endif
#include <shlobj.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <algorithm>
#include <cmath>
#include <vector>

#include "re/launcher/box_view.h"
#include "re/launcher/system.h"
#include "re/log.h"

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif

namespace re::launcher::ui {
namespace {

constexpr float kMinW = 640, kMinH = 480;

std::wstring wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
    return w;
}

std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.resize(static_cast<size_t>(n - 1));
    return s;
}

struct Window {
    Launcher& launcher;
    BoxView& view;
    HWND hwnd = nullptr;
    float scale = 1;
    bool tracking = false;
    DWORD last_tick = 0;
    uint32_t high_surrogate = 0;
    // controller
    HMODULE xinput_dll = nullptr;
    DWORD(WINAPI* xinput)(DWORD, void*) = nullptr;
    WORD pad_held = 0;
    DWORD pad_repeat_at = 0;
    bool quit = false;
};

// The layout of XINPUT_STATE, so that no SDK header for XInput is needed.
struct PadState {
    DWORD packet;
    WORD buttons;
    BYTE left_trigger, right_trigger;
    SHORT lx, ly, rx, ry;
};

std::string key_name_of(WPARAM vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num" + std::to_string(vk - VK_NUMPAD0);
    switch (vk) {
        case VK_SPACE:
            return "Space";
        case VK_RETURN:
            return "Enter";
        case VK_TAB:
            return "Tab";
        case VK_SHIFT:
            return "Shift";
        case VK_CONTROL:
            return "Ctrl";
        case VK_MENU:
            return "Alt";
        case VK_UP:
            return "Up";
        case VK_DOWN:
            return "Down";
        case VK_LEFT:
            return "Left";
        case VK_RIGHT:
            return "Right";
        case VK_INSERT:
            return "Insert";
        case VK_DELETE:
            return "Delete";
        case VK_HOME:
            return "Home";
        case VK_END:
            return "End";
        case VK_PRIOR:
            return "PageUp";
        case VK_NEXT:
            return "PageDown";
        case VK_CAPITAL:
            return "CapsLock";
        case VK_PAUSE:
            return "Pause";
        case VK_MULTIPLY:
            return "Num*";
        case VK_ADD:
            return "Num+";
        case VK_SUBTRACT:
            return "Num-";
        case VK_DIVIDE:
            return "Num/";
        case VK_DECIMAL:
            return "Num.";
        default:
            break;
    }
    const UINT ch = MapVirtualKeyW(static_cast<UINT>(vk), 2 /* MAPVK_VK_TO_CHAR */) & 0x7FFFFFFF;
    if (ch <= 0x20) return std::string();
    const wchar_t w[2] = {static_cast<wchar_t>(ch), 0};
    return narrow(w);
}

void key_down(Window& w, WPARAM vk) {
    KeyInput k;
    k.name = key_name_of(vk);
    k.code = int(vk);
    const bool ctrl = GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0;  // AltGr is Ctrl+Alt
    k.shift = GetKeyState(VK_SHIFT) < 0;
    k.ctrl = ctrl;
    switch (vk) {
        case VK_UP:
            k.key = Key::Up;
            break;
        case VK_DOWN:
            k.key = Key::Down;
            break;
        case VK_LEFT:
            k.key = Key::Left;
            break;
        case VK_RIGHT:
            k.key = Key::Right;
            break;
        case VK_RETURN:
            k.key = ctrl ? Key::Play : Key::Enter;
            break;
        case VK_SPACE:
            k.key = Key::Space;
            break;
        case VK_ESCAPE:
            k.key = Key::Escape;
            break;
        case VK_PRIOR:
            k.key = Key::PageUp;
            break;
        case VK_NEXT:
            k.key = Key::PageDown;
            break;
        case VK_BACK:
            k.key = Key::Back;
            break;
        case VK_DELETE:
            k.key = Key::Delete;
            break;
        case VK_HOME:
            k.key = Key::Home;
            break;
        case VK_END:
            k.key = Key::End;
            break;
        case VK_TAB:
            k.key = Key::Tab;
            break;
        default:
            if (ctrl && vk == 'F') k.key = Key::Search;
            if (ctrl && vk == 'V') k.key = Key::Paste;
            break;
    }
    w.view.key(k);
}

void poll_pad(Window& w, DWORD now) {
    if (!w.xinput || GetForegroundWindow() != w.hwnd) return;
    PadState s = {};
    if (w.xinput(0, &s) != ERROR_SUCCESS) return;
    WORD buttons = s.buttons;
    if (s.ly > 20000) buttons |= 0x0001;  // the left stick as the pad
    if (s.ly < -20000) buttons |= 0x0002;
    if (s.lx < -20000) buttons |= 0x0004;
    if (s.lx > 20000) buttons |= 0x0008;
    static const struct {
        WORD bit;
        Key key;
    } kMap[] = {{0x0001, Key::Up},     {0x0002, Key::Down},   {0x0004, Key::Left},
                {0x0008, Key::Right},  {0x0010, Key::Play},   {0x1000, Key::Enter},
                {0x2000, Key::Escape}, {0x0100, Key::PageUp}, {0x0200, Key::PageDown}};
    const WORD pressed = static_cast<WORD>(buttons & ~w.pad_held);
    const bool repeat = (buttons & 0x000F) && now >= w.pad_repeat_at;
    for (const auto& b : kMap) {
        if (!((pressed & b.bit) || (repeat && (buttons & b.bit & 0x000F)))) continue;
        KeyInput k;
        k.key = b.key;
        k.pad = true;
        w.view.key(k);
    }
    if (pressed & 0x000F)
        w.pad_repeat_at = now + 400;
    else if (repeat)
        w.pad_repeat_at = now + 120;
    w.pad_held = buttons;
}

void paint(Window& w, HDC dc) {
    const DWORD before = GetTickCount();
    const Canvas& c = w.view.render();
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = c.width();
    info.bmiHeader.biHeight = -c.height();  // top row first
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(dc, 0, 0, c.width(), c.height(), 0, 0, 0, c.height(), c.data(), &info, DIB_RGB_COLORS);
    if (GetTickCount() - before > 80) w.view.set_motion(false);  // a slow machine draws without motion
}

LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    Window* w = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        w = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(w));
        w->hwnd = hwnd;
    }
    if (!w) return DefWindowProcW(hwnd, message, wparam, lparam);
    const float x = float(GET_X_LPARAM(lparam)), y = float(GET_Y_LPARAM(lparam));
    switch (message) {
        case WM_SIZE:
            if (wparam != SIZE_MINIMIZED) {
                w->view.resize(LOWORD(lparam), HIWORD(lparam), w->scale);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_GETMINMAXINFO: {
            RECT r = {0, 0, LONG(kMinW * w->scale), LONG(kMinH * w->scale)};
            AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
            auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
            info->ptMinTrackSize = {r.right - r.left, r.bottom - r.top};
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT:  // PrintWindow, also of a hidden window
            paint(*w, reinterpret_cast<HDC>(wparam));
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            paint(*w, dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (!w->tracking) {
                TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, hwnd, 0};
                w->tracking = TrackMouseEvent(&t) != 0;
            }
            w->view.pointer(Pointer::Move, x, y);
            return 0;
        case WM_MOUSELEAVE:
            w->tracking = false;
            w->view.pointer(Pointer::Leave, -1, -1);
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            SetCapture(hwnd);
            w->view.pointer(Pointer::Down, x, y);
            return 0;
        case WM_LBUTTONUP:
            ReleaseCapture();
            w->view.pointer(Pointer::Up, x, y);
            return 0;
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN: {  // only a waiting key binding takes these
            KeyInput button;
            button.name = message == WM_RBUTTONDOWN ? "MouseRight" : "MouseMiddle";
            button.mouse = true;
            w->view.key(button);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            POINT p = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(hwnd, &p);
            w->view.wheel(float(p.x), float(p.y), float(static_cast<short>(HIWORD(wparam))) / 120.0f);
            return 0;
        }
        case WM_KEYDOWN:
            key_down(*w, wparam);
            return 0;
        case WM_SYSKEYDOWN:
            if (wparam == VK_F4) break;  // Alt+F4 closes
            key_down(*w, wparam);
            return 0;
        case WM_SYSCHAR:
            return 0;  // no system beep for Alt and a letter
        case WM_CHAR: {
            const uint32_t code = static_cast<uint32_t>(wparam);
            if (code >= 0xD800 && code < 0xDC00) {
                w->high_surrogate = code;
                return 0;
            }
            std::string utf8;
            if (code >= 0xDC00 && code < 0xE000 && w->high_surrogate)
                append_utf8(&utf8, 0x10000 + ((w->high_surrogate - 0xD800) << 10) + (code - 0xDC00));
            else
                append_utf8(&utf8, code);
            w->high_surrogate = 0;
            w->view.text(utf8);
            return 0;
        }
        case WM_CLOSE:
            w->view.request_close();
            return 0;
        case WM_DESTROY:
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

// One batch of events, the controller, motion and a repaint. false: the program is to end.
bool pump(Window& w) {
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 15, QS_ALLINPUT);
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) w.quit = true;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    const DWORD now = GetTickCount();
    poll_pad(w, now);
    w.view.tick((now - w.last_tick) / 1000.0);
    w.last_tick = now;
    if (w.view.dirty()) InvalidateRect(w.hwnd, nullptr, FALSE);
    UpdateWindow(w.hwnd);
    return !w.quit;
}

std::string pick_folder(HWND owner, const std::string& title, const std::string& start) {
    const std::wstring heading = wide(title), from = wide(start);
    BROWSEINFOW info = {};
    info.hwndOwner = owner;
    info.lpszTitle = heading.c_str();
    info.ulFlags = BIF_RETURNONLYFSDIRS | 0x40 /* BIF_NEWDIALOGSTYLE */;
    info.lParam = reinterpret_cast<LPARAM>(from.c_str());
    info.lpfn = [](HWND hwnd, UINT message, LPARAM, LPARAM data) -> int {
        if (message == BFFM_INITIALIZED) SendMessageW(hwnd, BFFM_SETSELECTIONW, TRUE, data);
        return 0;
    };
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&info);
    if (!id) return std::string();
    wchar_t path[MAX_PATH] = {};
    const bool ok = SHGetPathFromIDListW(id, path) != FALSE;
    CoTaskMemFree(id);
    return ok ? narrow(path) : std::string();
}

std::string pick_file(HWND owner, PathKind kind, const std::string& title, const std::string& filter,
                      const std::string& start) {
    if (kind == PathKind::Folder) return pick_folder(owner, title, start);
    // "SNES ROM|*.sfc;*.smc" into the double zero terminated form.
    std::wstring types = wide(filter.empty() ? "*|*.*" : filter);
    std::replace(types.begin(), types.end(), L'|', L'\0');
    types.append(2, L'\0');
    wchar_t path[4096] = {};
    const std::wstring heading = wide(title), from = wide(dir_exists(start) ? start : parent_dir(start));
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = types.c_str();
    ofn.lpstrFile = path;
    ofn.nMaxFile = 4096;
    ofn.lpstrTitle = heading.c_str();
    ofn.lpstrInitialDir = from.empty() ? nullptr : from.c_str();
    ofn.Flags =
        OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (kind == PathKind::OpenFile ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT);
    // The first pattern of the filter is the ending of a name typed without one.
    const size_t dot = filter.find("|*.");
    const std::wstring ending = dot == std::string::npos
                                    ? std::wstring()
                                    : wide(filter.substr(dot + 3, filter.find_first_of(";|", dot + 3) - dot - 3));
    if (!ending.empty() && ending != L"*") ofn.lpstrDefExt = ending.c_str();
    const BOOL ok = kind == PathKind::OpenFile ? GetOpenFileNameW(&ofn) : GetSaveFileNameW(&ofn);
    return ok ? narrow(path) : std::string();
}

std::string clipboard(HWND owner) {
    if (!OpenClipboard(owner)) return std::string();
    std::string out;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* w = static_cast<const wchar_t*>(GlobalLock(data))) {
            out = narrow(w);
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return out;
}

HICON make_icon(const Picture& p) {
    if (p.empty()) return nullptr;
    BITMAPV4HEADER header = {};
    header.bV4Size = sizeof(header);
    header.bV4Width = p.width;
    header.bV4Height = -p.height;
    header.bV4Planes = 1;
    header.bV4BitCount = 32;
    header.bV4V4Compression = BI_BITFIELDS;
    header.bV4RedMask = 0x00FF0000, header.bV4GreenMask = 0x0000FF00, header.bV4BlueMask = 0x000000FF;
    header.bV4AlphaMask = 0xFF000000;
    void* bits = nullptr;
    HDC dc = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    HBITMAP mask = CreateBitmap(p.width, p.height, 1, 1, nullptr);
    HICON icon = nullptr;
    if (color && mask && bits) {
        CopyMemory(bits, p.argb.data(), static_cast<size_t>(p.width) * p.height * 4);
        ICONINFO info = {TRUE, 0, 0, mask, color};
        icon = CreateIconIndirect(&info);
    }
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

// What the person made of the window. `opened` is its client size at the start: a window nobody touched keeps the
// stored size, also when the screen was too small for it.
void take_size(const Window& w, SIZE opened, SIZE frame, WindowSize& size) {
    WINDOWPLACEMENT place = {};
    place.length = sizeof(place);
    if (!GetWindowPlacement(w.hwnd, &place)) return;
    size.maximized = place.showCmd == SW_SHOWMAXIMIZED ||
                     (place.showCmd == SW_SHOWMINIMIZED && (place.flags & WPF_RESTORETOMAXIMIZED) != 0);
    const RECT& r = place.rcNormalPosition;  // the size without maximized and minimized
    const LONG width = r.right - r.left - frame.cx, height = r.bottom - r.top - frame.cy;
    if (width == opened.cx && height == opened.cy) return;
    size.width = int(std::lround(float(width) / w.scale));
    size.height = int(std::lround(float(height) / w.scale));
}

// Shows the window above all others. Started through a program in between (`explorer.exe <file>`, as terminals and
// editors do for a clicked path) the process has no right to the foreground, and Windows puts its window behind a
// maximized one: it looks as if nothing had started. The order of the windows is free, only the keyboard stays where it
// is then.
void show_on_top(HWND hwnd, bool maximized) {
    ShowWindow(hwnd, maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    if (GetForegroundWindow() == hwnd) return;
    constexpr UINT kOrderOnly = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, kOrderOnly);
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, kOrderOnly);
    SetForegroundWindow(hwnd);
}

}  // namespace

int run_window(Launcher& launcher, BoxView& view, WindowSize& size) {
    // Sharp on high-DPI screens; not there before Vista.
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll"))
        if (auto aware = reinterpret_cast<BOOL(WINAPI*)()>(
                reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDPIAware"))))
            aware();
    const HRESULT com = CoInitialize(nullptr);  // the folder dialog

    Window w{launcher, view};
    HDC screen = GetDC(nullptr);
    w.scale = std::max(1.0f, GetDeviceCaps(screen, LOGPIXELSX) / 96.0f);
    ReleaseDC(nullptr, screen);

    RECT work = {0, 0, 1024, 768};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    RECT frame = {0, 0, 0, 0};
    AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
    const int frame_w = frame.right - frame.left, frame_h = frame.bottom - frame.top;
    const int work_w = work.right - work.left, work_h = work.bottom - work.top;
    // A window that does not fit the screen is made smaller: the layout follows, Play must stay on it.
    int client_w = int(std::lround(float(size.width > 0 ? size.width : 1180) * w.scale));
    int client_h = int(std::lround(float(size.height > 0 ? size.height : 740) * w.scale));
    client_w = std::min(client_w, work_w - frame_w);
    client_h = std::min(client_h, work_h - frame_h);

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    wc.hIcon = make_icon(view.theme().icon);
    if (!wc.hIcon) wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"anvil_launcher";
    RegisterClassExW(&wc);

    const std::wstring title = wide(launcher.info.title);
    const int outer_w = client_w + frame_w, outer_h = client_h + frame_h;
    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW, work.left + std::max(0, (work_w - outer_w) / 2),
        work.top + std::max(0, (work_h - outer_h) / 2), outer_w, outer_h, nullptr, nullptr, instance, &w);
    if (!hwnd) {
        re::log_line("%s: no window (%lu)", launcher.info.id.c_str(), GetLastError());
        return 1;
    }

    RECT client = {};
    GetClientRect(hwnd, &client);

    w.xinput_dll = LoadLibraryW(L"xinput1_4.dll");
    if (!w.xinput_dll) w.xinput_dll = LoadLibraryW(L"xinput1_3.dll");
    if (!w.xinput_dll) w.xinput_dll = LoadLibraryW(L"xinput9_1_0.dll");
    if (w.xinput_dll)
        w.xinput = reinterpret_cast<DWORD(WINAPI*)(DWORD, void*)>(
            reinterpret_cast<void*>(GetProcAddress(w.xinput_dll, "XInputGetState")));

    BOOL animations = TRUE;
    SystemParametersInfoW(0x1042 /* SPI_GETCLIENTAREAANIMATION */, 0, &animations, 0);
    view.set_motion(animations != FALSE && !launcher.background());
    Host host;
    host.pick = [&w](PathKind kind, const std::string& t, const std::string& filter, const std::string& start) {
        return pick_file(w.hwnd, kind, t, filter, start);
    };
    host.clipboard = [&w] { return clipboard(w.hwnd); };
    host.pump = [&w] { return pump(w); };
    view.set_host(std::move(host));

    // An unattended run draws into the hidden window and ends by itself.
    if (!launcher.background()) show_on_top(hwnd, size.maximized);
    w.last_tick = GetTickCount();
    const DWORD started = w.last_tick;
    const int quit_after = launcher.switches().quit_after;
    while (pump(w) && !view.closing())
        if (quit_after > 0 && GetTickCount() - started >= static_cast<DWORD>(quit_after) * 1000) break;

    view.set_host(Host{});
    take_size(w, {client.right, client.bottom}, {frame_w, frame_h}, size);
    DestroyWindow(hwnd);
    if (w.xinput_dll) FreeLibrary(w.xinput_dll);
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

}  // namespace re::launcher::ui
