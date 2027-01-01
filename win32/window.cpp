// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Main window on Win32. Every function is the W version, and closing only sets a flag: WM_QUIT would end the next
// window of the same thread as well.
#include "re/win32/window.h"

#include <windows.h>

#include <windowsx.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "display_switch.h"
#include "gdi_picture.h"
#include "re/background.h"
#include "re/perf.h"
#include "re/viewport.h"
#include "re/win32/gamepad.h"
#include "unfocused_input.h"

namespace re::win32 {
namespace {

constexpr wchar_t kClassName[] = L"anvil_window";
constexpr wchar_t kGlClassName[] = L"anvil_window_gl";
constexpr DWORD kWindowedStyle = WS_OVERLAPPEDWINDOW;
constexpr LONG kOversizeLimit = 16384;
// Posted to itself: set the display mode of the exclusive full screen again.
constexpr UINT kReapplyMode = 0xBFFF;  // the last one of the WM_APP range, games count from the first
constexpr std::size_t kMaxText = 256;  // bytes of typed text kept for take_text
constexpr std::intptr_t kExtendedKey = 1 << 24;
constexpr std::intptr_t kAltHeld = 1 << 29;
constexpr std::intptr_t kRepeated = 1 << 30;

std::wstring wide(const std::string& utf8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring out(std::size_t(n), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), &out[0], n);
    return out;
}

void append_utf8(std::string& out, int code_point) {
    const wchar_t units[2] = {code_point < 0x10000 ? wchar_t(code_point) : wchar_t(0xD7C0 + (code_point >> 10)),
                              wchar_t(0xDC00 | (code_point & 0x3FF))};
    char bytes[4];
    const int n = WideCharToMultiByte(CP_UTF8, 0, units, code_point < 0x10000 ? 1 : 2, bytes, 4, nullptr, nullptr);
    out.append(bytes, std::size_t(n));
}

// Without it Windows stretches the picture on screens above 100 % and reports sizes that are not real pixels. Missing
// on Windows XP, which does not scale.
void enable_dpi_awareness() {
    // Through void*: the compiler warns about a cast between function types.
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    void* const context = reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
    if (context) {
        // Per Monitor v2, also when the window moves to a display with a different scale. Use the handle value so
        // this still builds with Windows SDKs that predate DPI_AWARENESS_CONTEXT.
        const auto set_context = reinterpret_cast<BOOL(WINAPI*)(HANDLE)>(context);
        if (set_context(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) return;
    }
    void* const system = reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDPIAware"));
    if (system) reinterpret_cast<BOOL(WINAPI*)()>(system)();
}

// A game may have already declared system awareness in its manifest. Adopt Per Monitor v2 for this window
// even in that process, and restore the caller's context after querying or placing a window.
class WindowDpiScope {
public:
    WindowDpiScope() {
        const auto address =
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"));
        set_context_ = reinterpret_cast<SetContext>(address);
        if (set_context_) previous_ = set_context_(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)));
    }
    ~WindowDpiScope() {
        if (previous_) set_context_(previous_);
    }
    WindowDpiScope(const WindowDpiScope&) = delete;
    WindowDpiScope& operator=(const WindowDpiScope&) = delete;

private:
    using SetContext = HANDLE(WINAPI*)(HANDLE);
    SetContext set_context_ = nullptr;
    HANDLE previous_ = nullptr;
};

RECT to_win(const re::Rect& r) {
    return {r.left, r.top, r.right, r.bottom};
}

re::Rect from_win(const RECT& r) {
    return {r.left, r.top, r.right, r.bottom};
}

MONITORINFO monitor_info(HMONITOR monitor) {
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    return info;
}

HMONITOR primary_monitor() {
    return MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
}

HMONITOR monitor_of(const re::Rect& rect) {
    const RECT r = to_win(rect);
    return MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
}

int placement_dpi(HMONITOR monitor) {
    // Match the desktop coordinate space of the process. The API returns system DPI for anvil's system-aware
    // windows and monitor DPI for a game declared per-monitor aware. Load it dynamically for XP.
    constexpr DWORD kSearchSystem32 = 0x00000800;  // LOAD_LIBRARY_SEARCH_SYSTEM32
    if (const HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, kSearchSystem32)) {
        using GetMonitorDpi = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        auto* const address = reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor"));
        UINT x = 0, y = 0;
        constexpr int kEffectiveDpi = 0;
        const bool ok = address && SUCCEEDED(reinterpret_cast<GetMonitorDpi>(address)(monitor, kEffectiveDpi, &x, &y));
        FreeLibrary(shcore);
        if (ok && x > 0) return int(x);
    }
    const HDC screen = GetDC(nullptr);
    if (!screen) return 96;
    const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    return dpi > 0 ? dpi : 96;
}

std::vector<WindowScreen> placement_screens() {
    std::vector<WindowScreen> screens;
    const auto visit = [](HMONITOR monitor, HDC, RECT*, LPARAM param) -> BOOL {
        auto& result = *reinterpret_cast<std::vector<WindowScreen>*>(param);
        const MONITORINFO info = monitor_info(monitor);
        const WindowScreen screen{from_win(info.rcWork), placement_dpi(monitor)};
        if (info.dwFlags & MONITORINFOF_PRIMARY)
            result.insert(result.begin(), screen);
        else
            result.push_back(screen);
        return TRUE;
    };
    EnumDisplayMonitors(nullptr, nullptr, visit, reinterpret_cast<LPARAM>(&screens));
    return screens;
}

LONG change_display(const wchar_t* device, DEVMODEW* mode, DWORD flags) {
    return ChangeDisplaySettingsExW(device, mode, nullptr, flags, nullptr);
}

DisplaySwitch display_switch = change_display;

std::wstring device_of(HMONITOR monitor) {
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    return info.szDevice;
}

// The monitor of a device. After a mode change the window may lie on another one, because the monitors moved.
HMONITOR monitor_with(const std::wstring& device) {
    struct Search {
        const std::wstring& device;
        HMONITOR found = nullptr;
    } search = {device};
    const auto visit = [](HMONITOR monitor, HDC, RECT*, LPARAM param) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(param);
        if (device_of(monitor) != s.device) return TRUE;
        s.found = monitor;
        return FALSE;
    };
    EnumDisplayMonitors(nullptr, nullptr, visit, reinterpret_cast<LPARAM>(&search));
    return search.found ? search.found : primary_monitor();
}

DisplayMode to_mode(const DEVMODEW& mode) {
    const int hz = int(mode.dmDisplayFrequency);
    return {int(mode.dmPelsWidth), int(mode.dmPelsHeight), hz > 1 ? hz : 0};  // 0 and 1: the default
}

// Largest first, each one once. Takes more than a second with some drivers.
std::vector<DisplayMode> modes_of(const std::wstring& device) {
    std::vector<DisplayMode> modes;
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    for (DWORD i = 0; EnumDisplaySettingsW(device.c_str(), i, &mode); ++i)
        if (mode.dmBitsPerPel == 32) modes.push_back(to_mode(mode));
    const auto rank = [](const DisplayMode& m) { return std::make_tuple(m.width, m.height, m.hz); };
    std::sort(modes.begin(), modes.end(),
              [&](const DisplayMode& a, const DisplayMode& b) { return rank(a) > rank(b); });
    modes.erase(std::unique(modes.begin(), modes.end(),
                            [&](const DisplayMode& a, const DisplayMode& b) { return rank(a) == rank(b); }),
                modes.end());
    return modes;
}

// What the user has set, also while a program has changed the mode.
DisplayMode desktop_mode(const std::wstring& device) {
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    return EnumDisplaySettingsW(device.c_str(), ENUM_REGISTRY_SETTINGS, &mode) ? to_mode(mode) : DisplayMode{};
}

// Use the target monitor's frame metrics on current Windows and keep the XP fallback.
RECT client_frame(WindowSize size, int dpi) {
    RECT frame = {0, 0, size.width, size.height};
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    const auto address = reinterpret_cast<void*>(GetProcAddress(user32, "AdjustWindowRectExForDpi"));
    using AdjustForDpi = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    if (!address || !reinterpret_cast<AdjustForDpi>(address)(&frame, kWindowedStyle, FALSE, 0, UINT(dpi)))
        AdjustWindowRect(&frame, kWindowedStyle, FALSE);
    return frame;
}

std::optional<Rect> fixed_window_bounds(WindowSize size, const RECT& work, const RECT& position, int dpi) {
    const auto frame = client_frame(size, dpi);
    const LONG w = frame.right - frame.left, h = frame.bottom - frame.top;
    if (w > work.right - work.left || h > work.bottom - work.top) return std::nullopt;
    const LONG x = std::clamp(position.left, work.left, work.right - w);
    const LONG y = std::clamp(position.top, work.top, work.bottom - h);
    return from_win({x, y, x + w, y + h});
}

RECT normal_bounds(HWND window, HMONITOR monitor) {
    RECT bounds = {};
    if (!(IsIconic(window) || IsZoomed(window))) {
        GetWindowRect(window, &bounds);
        return bounds;
    }
    WINDOWPLACEMENT place = {};
    place.length = sizeof(place);
    if (!GetWindowPlacement(window, &place)) return bounds;
    bounds = place.rcNormalPosition;
    // The placement API uses workspace coordinates for this style.
    const auto info = monitor_info(monitor);
    OffsetRect(&bounds, info.rcWork.left - info.rcMonitor.left, info.rcWork.top - info.rcMonitor.top);
    return bounds;
}

// Outer rectangle of a window with this client area in the middle of the work area. One that is too large starts in the
// top left corner, so the title bar stays in reach.
re::Rect centered(HMONITOR monitor, int client_w, int client_h) {
    const RECT frame = client_frame({client_w, client_h}, placement_dpi(monitor));
    const RECT work = monitor_info(monitor).rcWork;
    const LONG w = frame.right - frame.left, h = frame.bottom - frame.top;
    const LONG x = std::max(work.left, (work.left + work.right - w) / 2);
    const LONG y = std::max(work.top, (work.top + work.bottom - h) / 2);
    return from_win({x, y, x + w, y + h});
}

DWORD tile_style(const re::Rect& tile) {
    const RECT r = to_win(tile);
    // Outside all screens it gets no taskbar button.
    return WS_EX_NOACTIVATE | (MonitorFromRect(&r, MONITOR_DEFAULTTONULL) ? WS_EX_APPWINDOW : 0);
}

// What reaches a window that is never activated when somebody clicks its taskbar button.
bool is_taskbar_click(UINT msg, WPARAM wparam) {
    const WPARAM command = wparam & 0xFFF0;  // the low four bits belong to Windows
    return (msg == WM_ACTIVATE && LOWORD(wparam) != WA_INACTIVE) ||
           (msg == WM_SYSCOMMAND && (command == SC_MINIMIZE || command == SC_RESTORE));
}

HICON make_icon(const std::uint32_t* argb_pixels, int w, int h) {
    BITMAPV4HEADER header = {};
    header.bV4Size = sizeof(header);
    header.bV4Width = w;
    header.bV4Height = -h;  // top down
    header.bV4Planes = 1;
    header.bV4BitCount = 32;
    header.bV4V4Compression = BI_BITFIELDS;
    header.bV4RedMask = 0x00FF0000, header.bV4GreenMask = 0x0000FF00, header.bV4BlueMask = 0x000000FF;
    header.bV4AlphaMask = 0xFF000000;
    void* bits = nullptr;
    const HBITMAP color =
        CreateDIBSection(nullptr, reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
    const HBITMAP mask = CreateBitmap(w, h, 1, 1, nullptr);
    HICON icon = nullptr;
    if (color && mask && bits) {
        std::copy_n(argb_pixels, std::size_t(w) * std::size_t(h), static_cast<std::uint32_t*>(bits));
        ICONINFO info = {TRUE, 0, 0, mask, color};
        icon = CreateIconIndirect(&info);
    }
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

}  // namespace

DisplayMode choose_mode(const std::vector<DisplayMode>& modes, int want_w, int want_h, int desktop_hz) {
    const auto rank = [&](const DisplayMode& m) {
        const bool too_fast = m.hz > desktop_hz;
        return std::make_tuple(std::abs(m.width - want_w) + std::abs(m.height - want_h), -m.width, -m.height, too_fast,
                               too_fast ? m.hz : -m.hz);
    };
    const auto best = std::min_element(modes.begin(), modes.end(),
                                       [&](const DisplayMode& a, const DisplayMode& b) { return rank(a) < rank(b); });
    return best == modes.end() ? DisplayMode{} : *best;
}

DisplayMode choose_multiple(const std::vector<DisplayMode>& modes, int content_w, int content_h,
                            const DisplayMode& desktop) {
    if (content_w <= 0 || content_h <= 0) return {};
    for (int k = std::min(desktop.width / content_w, desktop.height / content_h); k > 0; --k) {
        const DisplayMode m = choose_mode(modes, content_w * k, content_h * k, desktop.hz);
        if (m.width == content_w * k && m.height == content_h * k) return m;
    }
    return {};
}

DisplaySwitch exchange_display_switch(DisplaySwitch replacement) {
    return std::exchange(display_switch, replacement);
}

struct WindowProcedure {
    static LRESULT CALLBACK call(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
        if (msg == WM_NCCREATE) {
            auto* created = static_cast<Window*>(reinterpret_cast<const CREATESTRUCTW*>(lparam)->lpCreateParams);
            created->handle_ = hwnd;  // CreateWindowExW returns later, the messages before that need it
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
            return DefWindowProcW(hwnd, msg, wparam, lparam);
        }
        auto* window = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        return window ? LRESULT(window->handle_message(msg, wparam, lparam))
                      : DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    static void register_class(const wchar_t* name, UINT style) {
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSW type = {};
        type.style = style;
        type.lpfnWndProc = call;
        type.hInstance = instance;
        type.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
        type.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
        type.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        type.lpszClassName = name;
        RegisterClassW(&type);  // fails for the second window, the class is there then
    }
};

Window::Window(const std::string& title_utf8, int client_w, int client_h, const WindowOptions& options,
               const GlConfig* gl)
    : background_((gl && gl->background) ||
                  re::background_mode(options.background_env ? options.background_env : "ANVIL_BACKGROUND")),
      hidden_(background_ || !options.visible),
      tiled_(options.tile != nullptr),
      placement_(options.placement_file, !hidden_ && !tiled_),
      oversize_(options.oversize),
      renderer_exclusive_(options.renderer_exclusive),
      content_w_(client_w),
      content_h_(client_h),
      alt_enter_switches_(options.alt_enter_switches),
      events_wanted_(options.events) {
    enable_dpi_awareness();
    const WindowDpiScope dpi_scope;
    // OpenGL keeps the device context of the window, so that one needs its own (CS_OWNDC).
    const wchar_t* const class_name = gl ? kGlClassName : kClassName;
    WindowProcedure::register_class(class_name, gl ? CS_OWNDC : 0);
    windowed_rect_ = options.tile ? *options.tile : centered(primary_monitor(), client_w, client_h);
    if (const auto saved = placement_.saved()) {
        const auto restored = restore_window_placement(*saved, placement_screens(),
                                                       options.explicit_size ? windowed_rect_ : Rect{}, windowed_rect_);
        if (restored.bounds.right > restored.bounds.left) {
            windowed_rect_ = restored.bounds;
            windowed_maximized_ = restored.maximized;
        }
    }
    const int w = windowed_rect_.right - windowed_rect_.left, h = windowed_rect_.bottom - windowed_rect_.top;
    // Background mode: outside all screens from the start, moving it there later would be seen.
    const int x = background_ ? re::kBackgroundPos : windowed_rect_.left;
    const int y = background_ ? re::kBackgroundPos : windowed_rect_.top;
    CreateWindowExW(tiled_ ? tile_style(windowed_rect_) : 0, class_name, wide(title_utf8).c_str(), kWindowedStyle, x, y,
                    w, h, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!handle_) throw std::runtime_error("Could not create the window (" + std::to_string(GetLastError()) + ")");
    // Windows asks for the size limit before WM_NCCREATE, so the window did not get a size above it yet.
    if (oversize_) SetWindowPos(handle_, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// The public constructors delegate: when they throw, the destructor cleans up.
Window::Window(const std::string& title_utf8, int client_w, int client_h, const WindowOptions& options)
    : Window(title_utf8, client_w, client_h, options, nullptr) {
    show(options);
}

Window::Window(const std::string& title_utf8, int client_w, int client_h, const GlConfig& gl,
               const WindowOptions& options)
    : Window(title_utf8, client_w, client_h, options, &gl) {
    create_gl(gl);  // before the window is seen: without OpenGL none appears
    show(options);
}

void Window::show(const WindowOptions& options) {
    const WindowDpiScope dpi_scope;
    if (!tiled_ && options.window_size.valid() && !options.window_size.automatic()) {
        window_size_ = options.window_size;
        apply_requested_window_size();
    }
    // Never ShowWindow without activation: Windows replaces the first call of a process by what its parent asked for.
    constexpr UINT kShowInactive = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW;
    if (options.visible && background_) {
        offscreen_ = true;
        SetWindowPos(handle_, HWND_BOTTOM, 0, 0, 0, 0, kShowInactive);
    } else if (options.visible && tiled_) {
        SetWindowPos(handle_, HWND_NOTOPMOST, 0, 0, 0, 0, kShowInactive);
    } else if (options.visible) {
        ShowWindow(handle_, windowed_maximized_ ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    }
    RECT client = {};
    GetClientRect(handle_, &client);
    width_ = client.right, height_ = client.bottom;
    resized_ = false;  // the first size is no change
}

void Window::remember_placement() {
    if (!placement_.enabled() || !handle_ || mode_ != WindowMode::Windowed) return;
    const WindowDpiScope dpi_scope;
    const HMONITOR monitor = MonitorFromWindow(handle_, MONITOR_DEFAULTTONEAREST);
    const auto normal = normal_bounds(handle_, monitor);
    const bool maximized = IsIconic(handle_) ? placement_maximized_ : IsZoomed(handle_) != FALSE;
    placement_.remember({from_win(normal), placement_dpi(monitor), maximized}, mode_, !window_size_.automatic());
}

Window::~Window() {
    remember_placement();
    if (!placement_.save()) std::fputs("Could not save game window placement\n", stderr);
    release_mouse();
    restore_display();
    destroy_gl();
    if (handle_) {
        SetWindowLongPtrW(handle_, GWLP_USERDATA, 0);  // no callback into a game that is being destroyed
        DestroyWindow(handle_);
    }
    if (icon_) DestroyIcon(static_cast<HICON>(icon_));
}

bool Window::pump_messages() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) closed_ = true;  // from other code in the program
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        rethrow();
    }
    rethrow();  // PeekMessageW itself delivers sent messages
    if (std::exchange(close_requested_, false) && (!close_query_ || close_query_())) closed_ = true;
    update_clip();
    return !closed_;
}

void Window::rethrow() {
    if (error_) std::rethrow_exception(std::exchange(error_, nullptr));
}

void Window::wait(int milliseconds) {
    if (milliseconds <= 0) return;
    // MWMO_INPUTAVAILABLE: also for messages that are in the queue already.
    MsgWaitForMultipleObjectsEx(0, nullptr, DWORD(milliseconds), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
}

// ---- Messages ----

// An exception must not leave a window procedure, Windows is between it and pump_messages().
std::intptr_t Window::handle_message(unsigned msg, std::uintptr_t wparam, std::intptr_t lparam) {
    try {
        if (event_hook_) {
            const DWORD position = GetMessagePos();
            const MSG all = {handle_,
                             msg,
                             wparam,
                             lparam,
                             DWORD(GetMessageTime()),
                             {GET_X_LPARAM(position), GET_Y_LPARAM(position)}};
            if (event_hook_(&all)) return 0;
        }
        return process(msg, wparam, lparam);
    } catch (...) {
        if (!error_) error_ = std::current_exception();
        return DefWindowProcW(handle_, msg, wparam, lparam);
    }
}

// NOLINTNEXTLINE(readability-function-size): one case per message
std::intptr_t Window::process(unsigned msg, std::uintptr_t wparam, std::intptr_t lparam) {
    if (offscreen_ && is_taskbar_click(msg, wparam)) {
        reveal(true);
        return 0;
    }
    const int x = GET_X_LPARAM(lparam), y = GET_Y_LPARAM(lparam);
    switch (msg) {
        case WM_CLOSE:
            if (revealed_)
                reveal(false);
            else
                close_requested_ = true;
            return 0;
        case WM_QUERYENDSESSION:
            return !close_query_ || close_query_();
        case WM_ENDSESSION:
            if (wparam) closed_ = true;
            return 0;
        case WM_NCDESTROY: {
            const HWND gone = std::exchange(handle_, nullptr);
            SetWindowLongPtrW(gone, GWLP_USERDATA, 0);
            closed_ = true;
            return DefWindowProcW(gone, msg, wparam, lparam);
        }

        case WM_GETMINMAXINFO:
            if (!oversize_) break;
            reinterpret_cast<MINMAXINFO*>(lparam)->ptMaxTrackSize = {kOversizeLimit, kOversizeLimit};
            return 0;
        case WM_ENTERSIZEMOVE:
            dragging_edge_ = false;
            drag_start_ = {width_, height_};
            break;
        case WM_SIZING:
            dragging_edge_ = true;
            break;
        case WM_EXITSIZEMOVE:
            if (mode_ == WindowMode::Windowed && !window_size_.automatic() && std::exchange(dragging_edge_, false) &&
                drag_start_ != WindowSize{width_, height_}) {
                window_size_ = {};
                automatic_bounds_ = {};
                window_size_unavailable_ = false;
                window_size_reset_ = true;
            }
            break;
        case 0x02E0: {  // WM_DPICHANGED, missing from some XP SDKs
            if (hidden_ || mode_ != WindowMode::Windowed) break;
            const auto& suggested = *reinterpret_cast<const RECT*>(lparam);
            const auto work = monitor_info(MonitorFromRect(&suggested, MONITOR_DEFAULTTONEAREST)).rcWork;
            auto next = from_win(suggested);
            if (!window_size_.automatic() && !dragging_edge_) {
                const auto exact = fixed_window_bounds(window_size_, work, suggested, LOWORD(wparam));
                window_size_unavailable_ = !exact;
                if (exact) next = *exact;
            }
            SetWindowPos(handle_, nullptr, next.left, next.top, next.right - next.left, next.bottom - next.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SIZE:
            if (wparam == SIZE_MINIMIZED)
                release_input();
            else
                on_size(LOWORD(lparam), HIWORD(lparam), wparam == SIZE_MAXIMIZED);
            return 0;
        case WM_ERASEBKGND:
            if (paint_ || gl_context_) return 1;  // the game covers the whole client area
            break;
        case WM_PAINT:
            if (!paint_) break;
            ValidateRect(handle_, nullptr);  // before the call: if it throws, Windows must not ask again for ever
            paint_();
            return 0;

        case WM_ACTIVATE:  // the only one if another window of the program was active before
            if (LOWORD(wparam) != WA_INACTIVE && HIWORD(wparam) == 0) on_program_active(true);  // not minimised
            break;
        case WM_ACTIVATEAPP:
            on_program_active(wparam != 0);
            break;
        case kReapplyMode:
            if (!program_active_ || !changes_display() || exclusive_w_ != 0) return 0;  // it was left meanwhile
            if (IsIconic(handle_)) ShowWindow(handle_, SW_RESTORE);
            cover_monitor();
            return 0;
        case WM_SETFOCUS:
            on_focus();
            return 0;
        case WM_KILLFOCUS:
            release_input();
            return 0;
        case WM_ENTERSIZEMOVE:
            armed_ = false;
            release_mouse();
            release_keys();
            break;
        case WM_ENTERMENULOOP:
            release_keys();
            break;

        case WM_SYSKEYDOWN:
            if (wparam == VK_F4 && (lparam & kAltHeld)) {
                if (!(lparam & kRepeated)) PostMessageW(handle_, WM_CLOSE, 0, 0);
                return 0;
            }
            on_key_down(msg, int(wparam & 0xff), lparam);
            return 0;
        case WM_KEYDOWN:
            on_key_down(msg, int(wparam & 0xff), lparam);
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP:  // never to DefWindowProcW: F10 and Alt alone would open the system menu
            on_key_up(int(wparam & 0xff), lparam);
            return 0;
        case WM_CHAR:
            on_char(int(wparam & 0xffff), (lparam & kRepeated) != 0);
            return 0;
        case WM_SYSCHAR:
            if (wparam == VK_SPACE) break;  // Alt+Space opens the system menu
            return 0;                       // DefWindowProcW beeps, also for Alt+Enter

        case WM_SETCURSOR:
            if (!cursor_hidden_ || LOWORD(lparam) != HTCLIENT) break;
            SetCursor(nullptr);
            return TRUE;
        case WM_MOUSEMOVE:
            on_mouse_move(x, y);
            return 0;
        case WM_MOUSELEAVE: {
            mouse_inside_ = false;
            WindowEvent event;
            event.type = WindowEvent::Type::MouseLeave;
            add_event(event);
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
            on_button(kVkLButton, msg == WM_LBUTTONDOWN, x, y);
            return 0;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
            on_button(kVkRButton, msg == WM_RBUTTONDOWN, x, y);
            return 0;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
            on_button(kVkMButton, msg == WM_MBUTTONDOWN, x, y);
            return 0;
        case WM_MOUSEWHEEL: {
            WindowEvent event;
            event.type = WindowEvent::Type::Wheel;
            event.x = mouse_x_, event.y = mouse_y_;
            event.value = GET_WHEEL_DELTA_WPARAM(wparam);
            wheel_ += event.value;
            add_event(event);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(handle_, msg, wparam, lparam);
}

// Brings a background window into the middle of the primary screen or sends it away again, without the focus.
void Window::reveal(bool show) {
    revealed_ = show;
    offscreen_ = !show;
    int x = re::kBackgroundPos, y = re::kBackgroundPos;
    if (show) {
        const re::Rect r = centered(primary_monitor(), width_, height_);
        x = r.left, y = r.top;
    }
    SetWindowPos(handle_, show ? HWND_TOP : HWND_BOTTOM, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

void Window::add_event(WindowEvent event) {
    if (!events_wanted_) return;
    // The system also knows a key that went down before the window had the focus. Not asked without the focus: what
    // somebody types elsewhere is not for this window.
    const auto held = [this](int vk) { return keys_[vk] || (active_ && GetKeyState(vk) < 0); };
    event.shift = held(kVkShift);
    event.ctrl = alt_gr_ ? keys_[kVkControl] : held(kVkControl);
    events_.push_back(event);
}

void Window::on_size(int w, int h, bool maximized) {
    if (mode_ == WindowMode::Windowed) placement_maximized_ = maximized;
    if (paint_) InvalidateRect(handle_, nullptr, FALSE);  // the whole picture changes, not only the new strip
    if (w <= 0 || h <= 0 || (w == width_ && h == height_)) return;
    width_ = w, height_ = h;
    resized_ = true;
}

void Window::on_focus() {
    active_ = true;
    focus_lost_told_ = false;
    armed_ = mode_ != WindowMode::Windowed;
    WindowEvent event;
    event.type = WindowEvent::Type::FocusGained;
    add_event(event);
}

// Exclusive full screen: the desktop gets its mode back while the user works elsewhere.
void Window::on_program_active(bool active) {
    program_active_ = active;
    if (!changes_display()) return;
    if (active) {
        // Later, not inside the activation: the mode change sends messages that activate the window again.
        if (exclusive_w_ == 0) PostMessageW(handle_, kReapplyMode, 0, 0);
    } else if (exclusive_w_ != 0) {
        restore_display();
        ShowWindow(handle_, SW_MINIMIZE);
    }
}

bool Window::gameplay_key_down(int vk, std::initializer_list<int> foreground_only) const {
    if (vk < kVkBack || vk >= 0xff) return false;
    if (background_ || hidden_ || GetForegroundWindow() == handle_) return key_down(vk);
    if (!handle_) return false;
    return detail::unfocused_key_down(unfocused_input_, vk, foreground_only,
                                      [](int key) { return GetAsyncKeyState(key) < 0; });
}

GamepadState Window::read_gameplay_gamepad(int seat) const {
    if (!handle_ || background_ || hidden_) return {};
    return read_gamepad(seat, unfocused_input_ ? nullptr : handle_);
}

void Window::release_input() {
    active_ = false;
    std::fill(std::begin(keys_), std::end(keys_), false);
    alt_gr_ = false;
    mouse_left_ = mouse_right_ = mouse_middle_ = false;
    mouse_dx_ = mouse_dy_ = 0;
    if (handle_ && GetCapture() == handle_) ReleaseCapture();
    release_mouse();
    armed_ = false;
    if (std::exchange(focus_lost_told_, true)) return;
    WindowEvent event;
    event.type = WindowEvent::Type::FocusLost;
    add_event(event);
}

// ---- Keyboard ----

void Window::on_key_down(unsigned msg, int vk, std::intptr_t lparam) {
    const bool repeat = (lparam & kRepeated) != 0;
    if (vk == VK_RETURN && msg == WM_SYSKEYDOWN && (lparam & kAltHeld)) return on_alt_enter(repeat);
    // Alt was let go first: the Enter that switched the mode repeats without it.
    if (vk == VK_RETURN && repeat && !keys_[vk]) return;

    track_alt_gr(msg, vk, lparam);
    keys_[vk] = true;
    if (!repeat) {
        if (vk == VK_OEM_PLUS || vk == VK_ADD) ++plus_minus_;
        if (vk == VK_OEM_MINUS || vk == VK_SUBTRACT) --plus_minus_;
    }
    if (vk == VK_ESCAPE && escape_closes_) close_requested_ = true;
    WindowEvent event;
    event.type = WindowEvent::Type::KeyDown;
    event.key = vk;
    event.scan = int(lparam >> 16 & 0x7f) | ((lparam & kExtendedKey) ? 0x80 : 0);
    event.repeat = repeat;
    add_event(event);
}

// Windows reports AltGr as left Ctrl and right Alt of the same moment. Then there was no Ctrl.
void Window::track_alt_gr(unsigned msg, int vk, std::intptr_t lparam) {
    const long time = GetMessageTime();
    if (vk == VK_MENU && msg == WM_KEYDOWN && (lparam & kExtendedKey) && last_key_down_ == VK_CONTROL &&
        last_key_time_ == time) {
        take_back_key(VK_CONTROL);
        alt_gr_ = true;
    }
    const bool real_control = vk == VK_CONTROL && (keys_[vk] || (lparam & kExtendedKey));
    last_key_down_ = real_control ? 0 : vk;
    last_key_time_ = time;
}

void Window::on_alt_enter(bool repeat) {
    if (repeat || tiled_) return;
    if (alt_enter_switches_) {
        set_mode(mode_ == WindowMode::Windowed ? fullscreen_kind_ : WindowMode::Windowed);
        mode_changed_ = true;
    } else {
        ++alt_enter_presses_;
    }
}

void Window::on_key_up(int vk, std::intptr_t lparam) {
    last_key_down_ = 0;
    if (vk == VK_MENU) alt_gr_ = false;
    if (!std::exchange(keys_[vk], false)) return;
    WindowEvent event;
    event.type = WindowEvent::Type::KeyUp;
    event.key = vk;
    event.scan = int(lparam >> 16 & 0x7f) | ((lparam & kExtendedKey) ? 0x80 : 0);
    add_event(event);
}

void Window::release_keys() {
    for (int vk = 0; vk < 256; ++vk)
        if (keys_[vk]) on_key_up(vk, 0);
}

// The key that just went down turned out to be none. If the game took its event already, it gets the KeyUp.
void Window::take_back_key(int vk) {
    if (!events_.empty() && events_.back().type == WindowEvent::Type::KeyDown && events_.back().key == vk) {
        events_.pop_back();
        keys_[vk] = false;
    } else {
        on_key_up(vk, 0);
    }
}

void Window::set_text_input(bool on) {
    if (on == text_input_) return;
    text_input_ = on;
    text_.clear();
    high_surrogate_ = 0;
}

void Window::on_char(int utf16, bool repeat) {
    if (!text_input_) return;
    if (utf16 == VK_RETURN && repeat && !keys_[VK_RETURN]) return;  // of Alt+Enter, see on_key_down
    if (IS_HIGH_SURROGATE(utf16)) {
        high_surrogate_ = utf16;
        return;
    }
    WindowEvent event;
    event.type = WindowEvent::Type::Text;
    event.value = utf16;
    const int high = std::exchange(high_surrogate_, 0);
    if (IS_LOW_SURROGATE(utf16)) event.value = high ? 0x10000 + ((high & 0x3FF) << 10) + (utf16 & 0x3FF) : 0xFFFD;
    if (alt_gr_ && last_key_down_ != 0 && last_key_down_ != VK_MENU) take_back_key(std::exchange(last_key_down_, 0));
    add_event(event);
    if (event.value < 32 || event.value == 127) return;  // control codes
    std::string bytes;
    append_utf8(bytes, event.value);
    if (text_.size() + bytes.size() <= kMaxText) text_ += bytes;
}

// ---- Mouse ----

void Window::on_mouse_move(int x, int y) {
    const int middle_x = width_ / 2, middle_y = height_ / 2;
    if (pointer_held_ && x == middle_x && y == middle_y) {  // the answer to warp_pointer()
        last_x_ = x, last_y_ = y;
        return;
    }
    const bool known = std::exchange(mouse_inside_, true);
    const int dx = known ? x - last_x_ : 0, dy = known ? y - last_y_ : 0;
    last_x_ = x, last_y_ = y;
    // Not for a window that was never shown: the pointer cannot be over it, Windows would say so at once.
    if (!known && IsWindowVisible(handle_)) {
        TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, handle_, 0};
        TrackMouseEvent(&track);
    }
    if (known && dx == 0 && dy == 0) return;  // Windows also sends it when windows change under the pointer
    if (pointer_held_) {
        mouse_x_ = std::clamp(mouse_x_ + dx, 0, width_ - 1);
        mouse_y_ = std::clamp(mouse_y_ + dy, 0, height_ - 1);
        warp_pointer(middle_x, middle_y);
    } else {
        mouse_x_ = x, mouse_y_ = y;
    }
    mouse_seen_ = true;
    mouse_dx_ += dx, mouse_dy_ += dy;
    WindowEvent event;
    event.type = WindowEvent::Type::MouseMove;
    event.x = mouse_x_, event.y = mouse_y_;
    add_event(event);
}

void Window::on_button(int vk, bool down, int x, int y) {
    if (pointer_held_) x = mouse_x_, y = mouse_y_;
    bool& held = vk == kVkLButton ? mouse_left_ : vk == kVkRButton ? mouse_right_ : mouse_middle_;
    const bool was_held = std::exchange(held, down);
    if (down) {
        mouse_x_ = x, mouse_y_ = y;
        mouse_seen_ = true;
        armed_ = true;
        if (!hidden_) SetCapture(handle_);                     // a drag goes on outside the window
        if (tiled_ && !hidden_) SetForegroundWindow(handle_);  // WS_EX_NOACTIVATE: not by itself
    } else {
        if (!mouse_left_ && !mouse_right_ && !mouse_middle_ && GetCapture() == handle_) ReleaseCapture();
        if (!was_held) return;  // pressed before the window had the focus
    }
    WindowEvent event;
    event.type = down ? WindowEvent::Type::ButtonDown : WindowEvent::Type::ButtonUp;
    event.key = vk;
    event.x = x, event.y = y;
    add_event(event);
}

void Window::mouse_in(int src_w, int src_h, int& x, int& y) const {
    const re::ViewRect r = re::fit_view(src_w, src_h, width_, height_, integer_, zoom_);
    re::window_to_image(r, src_w, src_h, mouse_x_, mouse_y_, x, y);
}

void Window::mouse_delta(int& dx, int& dy) {
    dx = std::exchange(mouse_dx_, 0);
    dy = std::exchange(mouse_dy_, 0);
    delta_used_ = true;
}

void Window::set_cursor_hidden(bool hidden) {
    if (hidden == cursor_hidden_) return;
    cursor_hidden_ = hidden;
    // WM_SETCURSOR only comes with the next motion.
    if (mouse_inside_ && !hidden_) SetCursor(hidden ? nullptr : LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
}

void Window::set_mouse_confined(bool want) {
    want_clip_ = want && !tiled_;
    update_clip();
}

bool Window::clip_rect(re::Rect& r) const {
    r = clipped_ ? re::Rect{0, 0, width_, height_} : re::Rect{};
    return clipped_;
}

void Window::warp_pointer(int x, int y) {
    POINT p = {x, y};
    ClientToScreen(handle_, &p);
    SetCursorPos(p.x, p.y);
}

// The pointer goes on where the game believes it is.
void Window::free_pointer() {
    if (!std::exchange(pointer_held_, false)) return;
    last_x_ = mouse_x_, last_y_ = mouse_y_;
    if (active_) warp_pointer(mouse_x_, mouse_y_);  // without the focus it belongs to somebody else already
}

void Window::release_mouse() {
    free_pointer();
    delta_used_ = false;
    if (std::exchange(clipped_, false)) ClipCursor(nullptr);
}

void Window::update_clip() {
    if (!(want_clip_ && armed_ && active_) || hidden_ || !handle_) {
        release_mouse();
        return;
    }
    RECT area = {}, now = {};
    GetClientRect(handle_, &area);
    MapWindowPoints(handle_, nullptr, reinterpret_cast<POINT*>(&area), 2);
    GetClipCursor(&now);
    if (!EqualRect(&area, &now)) ClipCursor(&area);  // Windows and other programs reset it at any time
    clipped_ = true;

    if (!(delta_used_ && cursor_hidden_)) {
        free_pointer();
    } else if (!pointer_held_) {
        pointer_held_ = true;
        warp_pointer(width_ / 2, height_ / 2);
    }
}

// ---- Display ----

void Window::present(const std::uint32_t* argb_pixels, int w, int h) {
    if (gl_context_) throw std::logic_error("present() in a window with OpenGL, use swap()");
    if (!argb_pixels || w <= 0 || h <= 0) return;
    content_w_ = w, content_h_ = h;
    if (!handle_ || IsIconic(handle_)) return;
    const re::perf::Image* panel = overlay_ ? overlay_->image(width_, height_) : nullptr;
    const HDC dc = GetDC(handle_);
    draw_picture(dc, {argb_pixels, w, h}, {width_, height_, integer_, blur_, zoom_}, panel, backdrop_);
    ReleaseDC(handle_, dc);
}

void Window::set_title(const std::string& title_utf8) {
    SetWindowTextW(handle_, wide(title_utf8).c_str());
}

void Window::set_icon(const std::uint32_t* argb_pixels, int w, int h) {
    if (!argb_pixels || w <= 0 || h <= 0) return;
    const HICON icon = make_icon(argb_pixels, w, h);
    if (!icon) return;  // no icon is no reason to stop
    SendMessageW(handle_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
    SendMessageW(handle_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    if (icon_) DestroyIcon(static_cast<HICON>(icon_));
    icon_ = icon;
}

bool Window::minimized() const {
    return !hidden_ && IsIconic(handle_) != FALSE;
}

int Window::fitting_scale(int src_w, int src_h, const char* /*background_env*/) {
    if (src_w <= 0 || src_h <= 0) return 1;
    enable_dpi_awareness();
    const WindowDpiScope dpi_scope;
    const auto monitor = primary_monitor();
    const RECT frame = client_frame({}, placement_dpi(monitor));
    const RECT work = monitor_info(monitor).rcWork;
    const LONG across = (work.right - work.left - (frame.right - frame.left)) / src_w;
    const LONG down = (work.bottom - work.top - (frame.bottom - frame.top)) / src_h;
    return int(std::max(1L, std::min(across, down)));
}

std::vector<DisplayMode> Window::display_modes(HWND__* window) {
    return modes_of(device_of(window ? MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) : primary_monitor()));
}

void Window::set_client_size(int w, int h) {
    if (tiled_ || w <= 0 || h <= 0 || mode_ != WindowMode::Windowed) return;
    const WindowDpiScope dpi_scope;
    if (!hidden_ && (IsIconic(handle_) || IsZoomed(handle_))) ShowWindow(handle_, SW_SHOWNOACTIVATE);  // restores it
    const HMONITOR monitor =
        hidden_ ? monitor_of(windowed_rect_) : MonitorFromWindow(handle_, MONITOR_DEFAULTTONEAREST);
    const re::Rect r = windowed_rect_ = centered(monitor, w, h);
    SetWindowPos(handle_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | (background_ ? SWP_NOMOVE : 0));
}

bool Window::set_window_size(WindowSize size) {
    if (tiled_ || !size.valid()) return false;
    if (mode_ == WindowMode::Windowed && !apply_window_size(size)) return false;
    if (size != window_size_) window_size_reset_ = false;
    window_size_ = size;
    window_size_unavailable_ = false;
    return true;
}

void Window::apply_requested_window_size() {
    window_size_unavailable_ = !apply_window_size(window_size_);
}

bool Window::apply_window_size(WindowSize size) {
    if (size.automatic() && automatic_bounds_.right <= automatic_bounds_.left) return true;
    const WindowDpiScope dpi_scope;
    const HMONITOR monitor =
        hidden_ ? monitor_of(windowed_rect_) : MonitorFromWindow(handle_, MONITOR_DEFAULTTONEAREST);
    const auto old = normal_bounds(handle_, monitor);
    const auto work = monitor_info(monitor).rcWork;
    const int dpi = placement_dpi(monitor);
    std::optional<Rect> bounds;
    if (size.automatic()) {
        const RECT at = hidden_ ? to_win(windowed_rect_) : old;
        const Rect normal = {at.left, at.top, at.left + automatic_bounds_.right - automatic_bounds_.left,
                             at.top + automatic_bounds_.bottom - automatic_bounds_.top};
        bounds = restore_window_placement({normal, dpi, false}, {{from_win(work), dpi}}).bounds;
    } else {
        const RECT position = hidden_ ? to_win(windowed_rect_) : old;
        bounds = fixed_window_bounds(size, work, position, dpi);
    }
    if (!bounds) return false;
    const bool maximized = IsZoomed(handle_) != FALSE, minimized = IsIconic(handle_) != FALSE;
    if (window_size_.automatic() && !size.automatic()) remember_placement();
    if (maximized || minimized) ShowWindow(handle_, SW_SHOWNOACTIVATE);
    constexpr UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    const auto& r = *bounds;
    const bool changed = SetWindowPos(handle_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                                      flags | (background_ ? SWP_NOMOVE : 0)) != FALSE;
    RECT client = {};
    GetClientRect(handle_, &client);
    if (!changed || (!size.automatic() && (client.right != size.width || client.bottom != size.height))) {
        SetWindowPos(handle_, nullptr, old.left, old.top, old.right - old.left, old.bottom - old.top, flags);
        if (maximized) ShowWindow(handle_, SW_SHOWMAXIMIZED);
        if (minimized) ShowWindow(handle_, SW_SHOWMINNOACTIVE);
        return false;
    }
    if (size.automatic())
        automatic_bounds_ = {};
    else if (automatic_bounds_.right <= automatic_bounds_.left)
        automatic_bounds_ = hidden_ ? windowed_rect_ : from_win(old);
    windowed_rect_ = r;
    windowed_maximized_ = false;
    return true;
}

re::Rect Window::planned_rect() const {
    if (hidden_)
        return mode_ == WindowMode::Windowed ? windowed_rect_
                                             : from_win(monitor_info(monitor_of(windowed_rect_)).rcMonitor);
    RECT r = {};
    GetWindowRect(handle_, &r);
    return from_win(r);
}

bool Window::take_alt_enter() {
    if (alt_enter_presses_ == 0) return false;
    --alt_enter_presses_;
    return true;
}

void Window::set_mode(WindowMode m) {
    if (m == mode_ || tiled_) return;
    const WindowDpiScope dpi_scope;
    release_mouse();
    const bool was_windowed = mode_ == WindowMode::Windowed;
    if (was_windowed) remember_placement();
    mode_ = m;
    armed_ = m != WindowMode::Windowed;
    if (hidden_) {
        if (m == WindowMode::Windowed) apply_requested_window_size();
        return;
    }
    restore_display();
    if (IsIconic(handle_)) ShowWindow(handle_, SW_RESTORE);
    WINDOWPLACEMENT place = {};
    place.length = sizeof(place);
    GetWindowPlacement(handle_, &place);
    if (m == WindowMode::Windowed) {
        SetWindowLongW(handle_, GWL_STYLE, LONG(kWindowedStyle | WS_VISIBLE));
        place.flags = 0;
        place.showCmd = windowed_maximized_ ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        place.rcNormalPosition = to_win(windowed_rect_);
        SetWindowPlacement(handle_, &place);
        // HWND_NOTOPMOST: Direct3D 9 puts its exclusive window above all others and leaves it there.
        SetWindowPos(handle_, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_NOACTIVATE);
        apply_requested_window_size();
        return;
    }
    if (was_windowed) {
        windowed_rect_ = from_win(place.rcNormalPosition);
        windowed_maximized_ = place.showCmd == SW_SHOWMAXIMIZED;
    }
    exclusive_chosen_ = false;
    cover_monitor();
}

void Window::cover_monitor() {
    HMONITOR monitor = MonitorFromWindow(handle_, MONITOR_DEFAULTTONEAREST);
    if (changes_display() && program_active_) {
        if (exclusive_w_ == 0) {
            const std::wstring device = device_of(monitor);
            if (std::exchange(display_device_, device) != device) {
                exclusive_chosen_ = false;
                device_modes_.clear();
            }
        }
        switch_display();
        monitor = monitor_with(display_device_);
    }
    const RECT r = monitor_info(monitor).rcMonitor;
    SetWindowLongW(handle_, GWL_STYLE, LONG(WS_POPUP | WS_VISIBLE));
    SetWindowPos(handle_, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

void Window::set_exclusive_size(int w, int h) {
    if (w <= 0 || h <= 0) w = h = 0;
    if (w == want_w_ && h == want_h_) return;
    want_w_ = w, want_h_ = h;
    exclusive_chosen_ = false;
    if (changes_display() && program_active_) cover_monitor();  // otherwise with the next switch
}

bool Window::changes_display() const {
    return mode_ == WindowMode::Exclusive && !renderer_exclusive_ && !hidden_;
}

// Sets the mode of the exclusive full screen on display_device_. If there is none, the desktop's stays.
void Window::switch_display() {
    if (!std::exchange(exclusive_chosen_, true)) {
        if (device_modes_.empty()) device_modes_ = modes_of(display_device_);
        const DisplayMode desktop = desktop_mode(display_device_);
        exclusive_mode_ = want_w_ > 0 ? choose_mode(device_modes_, want_w_, want_h_, desktop.hz)
                                      : choose_multiple(device_modes_, content_w_, content_h_, desktop);
    }
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    mode.dmPelsWidth = DWORD(exclusive_mode_.width), mode.dmPelsHeight = DWORD(exclusive_mode_.height);
    mode.dmBitsPerPel = 32;
    if (exclusive_mode_.hz > 0) {
        mode.dmFields |= DM_DISPLAYFREQUENCY;
        mode.dmDisplayFrequency = DWORD(exclusive_mode_.hz);
    }
    // CDS_FULLSCREEN: Windows takes the mode back by itself if the program dies.
    if (exclusive_mode_.width > 0 &&
        display_switch(display_device_.c_str(), &mode, CDS_FULLSCREEN) == DISP_CHANGE_SUCCESSFUL) {
        exclusive_w_ = exclusive_mode_.width, exclusive_h_ = exclusive_mode_.height;
        return;
    }
    exclusive_mode_ = {};   // not again with every activation
    device_modes_.clear();  // perhaps another monitor by now
    restore_display();
}

void Window::restore_display() {
    if (std::exchange(exclusive_w_, 0) == 0) return;
    exclusive_h_ = 0;
    display_switch(display_device_.c_str(), nullptr, 0);
}

}  // namespace re::win32
