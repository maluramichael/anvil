// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Window on Win32. No test shows a window on the screen of the user or takes the focus: the windows are never shown, in
// background mode, or on a desktop of their own (win32_window_modes). Only win32_window_reveal has a small window on
// the screen for a moment, without the focus.
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "re/background.h"
#include "re/test.h"
#include "re/window.h"
#include "window_cases.h"

using re::WindowMode;
using re::WindowOptions;
using re::test::check;
using re::win32::Window;
namespace cases = re::window_cases;

static_assert(std::is_same_v<re::Window, re::win32::Window>);

namespace {

constexpr LPARAM kExtended = 1 << 24;
constexpr LPARAM kAltHeld = 1 << 29;
constexpr LPARAM kRepeated = 1 << 30;
constexpr LPARAM kReleased = LPARAM(0xC0000000);

// Background mode for the length of one test.
class Background {
public:
    Background() { _putenv_s("ANVIL_BACKGROUND", "1"); }
    ~Background() { _putenv_s("ANVIL_BACKGROUND", ""); }
    Background(const Background&) = delete;
    Background& operator=(const Background&) = delete;
};

WindowOptions never_shown(WindowOptions options = {}) {
    options.visible = false;
    return options;
}

// The shared cases create their windows themselves: this one is never shown.
class HiddenWindow : public Window {
public:
    HiddenWindow(const std::string& title, int w, int h, const WindowOptions& options = {})
        : Window(title, w, h, never_shown(options)) {}
};

// What Windows sends for the input of tests/window_cases.h.
class Win32Feeder : public cases::WindowFeeder {
public:
    explicit Win32Feeder(Window& window) : hwnd_(window.handle()) {
        // Windows sends no relative motion. The cases start with a move to 10, 20 by 3, -4: it comes from here.
        send(WM_MOUSEMOVE, 0, MAKELPARAM(7, 24));
    }

    void key_down(int vk) override { send(WM_KEYDOWN, WPARAM(vk), 1); }
    void key_repeat(int vk) override { send(WM_KEYDOWN, WPARAM(vk), 1 | kRepeated); }
    void key_up(int vk) override { send(WM_KEYUP, WPARAM(vk), 1 | kReleased); }
    void text(int code_point) override { send(WM_CHAR, WPARAM(code_point), 1); }
    void alt_enter() override {
        send(WM_SYSKEYDOWN, VK_RETURN, 1 | kAltHeld);
        send(WM_SYSCHAR, VK_RETURN, 1 | kAltHeld);
    }
    void alt_enter_repeat() override {
        send(WM_SYSKEYDOWN, VK_RETURN, 1 | kAltHeld | kRepeated);
        send(WM_SYSCHAR, VK_RETURN, 1 | kAltHeld | kRepeated);
    }
    void wheel(int notches) override { send(WM_MOUSEWHEEL, WPARAM(notches * WHEEL_DELTA) << 16, 0); }
    void move(int x, int y, int /*dx*/, int /*dy*/) override { send(WM_MOUSEMOVE, 0, MAKELPARAM(x, y)); }
    void leave() override { send(WM_MOUSELEAVE, 0, 0); }
    void button(int vk, bool down, int x, int y) override {
        const UINT msg = vk == re::kVkLButton   ? (down ? WM_LBUTTONDOWN : WM_LBUTTONUP)
                         : vk == re::kVkRButton ? (down ? WM_RBUTTONDOWN : WM_RBUTTONUP)
                                                : (down ? WM_MBUTTONDOWN : WM_MBUTTONUP);
        send(msg, 0, MAKELPARAM(x, y));
    }
    void focus(bool gained) override { send(gained ? WM_SETFOCUS : WM_KILLFOCUS, 0, 0); }
    void close() override { send(WM_CLOSE, 0, 0); }

private:
    void send(UINT msg, WPARAM wparam, LPARAM lparam) { SendMessageW(hwnd_, msg, wparam, lparam); }

    HWND hwnd_;
};

bool on_a_monitor(const Window& w) {
    return MonitorFromWindow(w.handle(), MONITOR_DEFAULTTONULL) != nullptr;
}

RECT window_rect(const Window& w) {
    RECT r = {};
    GetWindowRect(w.handle(), &r);
    return r;
}

std::string to_text(const RECT& r) {
    return std::to_string(r.left) + " " + std::to_string(r.top) + " " + std::to_string(r.right) + " " +
           std::to_string(r.bottom);
}

bool same(const RECT& a, const re::Rect& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

MONITORINFO monitor_of(const Window& w) {
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromWindow(w.handle(), MONITOR_DEFAULTTOPRIMARY), &info);
    return info;
}

// Runs body on a thread whose windows are on a desktop of their own: shown for the program, never for the user.
void on_own_desktop(const std::function<void()>& body) {
    const HDESK desktop = CreateDesktopW(L"anvil_test", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    check(desktop != nullptr, "own desktop");
    if (!desktop) return;
    std::string error;
    std::thread([&] {
        if (!SetThreadDesktop(desktop)) {
            error = "SetThreadDesktop";
            return;
        }
        try {
            body();
        } catch (const std::exception& e) {
            error = e.what();
        }
    }).join();
    CloseDesktop(desktop);
    check(error.empty(), "no error on the own desktop " + error);
}

}  // namespace

RE_TEST(win32_window_keys_and_text) {
    cases::keys_and_text<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_control_codes) {
    cases::control_codes<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_modifiers) {
    cases::modifiers<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_mouse) {
    cases::mouse<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_relative_motion) {
    cases::relative_motion<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_focus_lost) {
    cases::focus_lost<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_events_off) {
    cases::events_off<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_alt_enter) {
    cases::alt_enter<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_close_query) {
    cases::close_query<HiddenWindow, Win32Feeder>();
}
RE_TEST(win32_window_display_modes) {
    cases::display_modes<HiddenWindow, Win32Feeder>();
}

RE_TEST(win32_window_never_shown) {
    Window w("anvil \xC3\xA4", 768, 672, never_shown());
    check(w.handle() != nullptr && w.native_handle() == w.handle(), "the window exists");
    check(!IsWindowVisible(w.handle()) && GetForegroundWindow() != w.handle(), "nobody sees it");
    check(w.width() == 768 && w.height() == 672 && !w.take_resized(), "client area in pixels");
    wchar_t title[32] = {};
    GetWindowTextW(w.handle(), title, 32);
    check(std::wstring(title) == L"anvil \u00E4", "the title is UTF-8");
    check(!w.background() && !w.minimized(), "not in background mode");

    w.set_client_size(640, 480);
    check(w.width() == 640 && w.height() == 480 && w.take_resized() && !w.take_resized(), "a new size is told once");

    const std::vector<std::uint32_t> pixels(16 * 16, 0xFF336699u);
    w.set_icon(pixels.data(), 16, 16);
    check(SendMessageW(w.handle(), WM_GETICON, ICON_BIG, 0) != 0, "set_icon() gives the window an icon");
    check(Window::fitting_scale(320, 240) >= 1 && Window::fitting_scale(100000, 100000) == 1, "fitting_scale");
}

RE_TEST(win32_window_oversize) {
    WindowOptions options = never_shown();
    options.oversize = true;
    Window w("anvil test", 7680, 4320, options);
    check(w.width() == 7680 && w.height() == 4320, "larger than the monitor from the start");
    w.set_client_size(10000, 5000);
    check(w.width() == 10000 && w.height() == 5000, "and later");
    MINMAXINFO limits = {};
    SendMessageW(w.handle(), WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&limits));
    check(limits.ptMaxTrackSize.x == 16384 && limits.ptMaxTrackSize.y == 16384, "limit 16384");
}

RE_TEST(win32_window_planned_modes) {
    Window w("anvil test", 320, 240, never_shown());
    const RECT before = window_rect(w);
    check(same(before, w.planned_rect()), "windowed: where it is");
    for (const WindowMode mode : {WindowMode::Borderless, WindowMode::Exclusive}) {
        w.set_mode(mode);
        check(w.mode() == mode && w.planned_mode() == mode, "the mode is recorded");
        check(same(monitor_of(w).rcMonitor, w.planned_rect()), "it would cover the monitor");
        const RECT now = window_rect(w);
        check(EqualRect(&now, &before) != FALSE, "a window that is not shown stays as it is");
    }
    w.set_mode(WindowMode::Windowed);
    check(same(before, w.planned_rect()), "back to the window");
    re::Rect clip = {};
    w.set_mouse_confined(true);
    check(!w.clip_rect(clip), "it never holds the mouse");
}

RE_TEST(win32_window_f10_and_alt) {
    Window w("anvil test", 320, 240, never_shown(cases::with_events()));
    const HWND h = w.handle();
    int menus = 0;
    w.set_event_hook([&](const void* msg) {
        menus += static_cast<const MSG*>(msg)->message == WM_SYSCOMMAND;
        return false;
    });
    SendMessageW(h, WM_SYSKEYDOWN, VK_F10, 1 | 0x44 << 16);
    check(w.key_down(re::kVkF10), "F10 is held");
    SendMessageW(h, WM_SYSKEYUP, VK_F10, 1 | 0x44 << 16 | kReleased);
    SendMessageW(h, WM_SYSKEYDOWN, VK_MENU, 1 | 0x38 << 16 | kAltHeld);
    SendMessageW(h, WM_SYSKEYUP, VK_MENU, 1 | 0x38 << 16 | kReleased);
    w.pump_messages();
    check(menus == 0, "neither opens the system menu");
    const std::vector<re::WindowEvent> events = w.take_events();
    check(cases::to_text(events) == "down 121, up 121, down 18, up 18", "both are keys like others");
    check(events.size() == 4 && events[0].scan == 0x44 && events[2].scan == 0x38, "with their scan codes");
    SendMessageW(h, WM_KEYDOWN, VK_RIGHT, 1 | 0x4D << 16 | kExtended);
    const std::vector<re::WindowEvent> right = w.take_events();
    check(right.size() == 1 && right[0].scan == 0xCD, "extended keys have 0x80 in the scan code");
}

RE_TEST(win32_window_alt_f4_closes) {
    Window w("anvil test", 320, 240, never_shown(cases::with_events()));
    SendMessageW(w.handle(), WM_SYSKEYDOWN, VK_F4, 1 | kAltHeld);
    check(w.take_events().empty(), "the game sees no F4");
    check(!w.pump_messages(), "Alt+F4 closes");
}

RE_TEST(win32_window_enter_after_alt_enter) {
    // Alt is let go before Enter: Enter goes on repeating as a normal key.
    Window w("anvil test", 320, 240, never_shown(cases::with_events()));
    Win32Feeder feed(w);
    w.set_text_input(true);
    w.take_events();
    feed.alt_enter();
    SendMessageW(w.handle(), WM_KEYDOWN, VK_RETURN, 1 | kRepeated);
    SendMessageW(w.handle(), WM_CHAR, VK_RETURN, 1 | kRepeated);
    feed.key_up(re::kVkReturn);
    cases::check_events(w, "", "the Enter of Alt+Enter is never in the list");
    feed.key_down(re::kVkReturn);
    feed.text(re::kVkReturn);
    cases::check_events(w, "down 13, text 13", "the next Enter is");
}

RE_TEST(win32_window_alt_gr) {
    // AltGr+8 on a German keyboard is [. Windows sends a left Ctrl that nobody pressed.
    Window w("anvil test", 320, 240, never_shown(cases::with_events()));
    const HWND h = w.handle();
    const auto press = [&](LPARAM flags) {
        SendMessageW(h, WM_KEYDOWN, VK_CONTROL, 1 | 0x1D << 16 | flags);
        SendMessageW(h, WM_KEYDOWN, VK_MENU, 1 | 0x38 << 16 | kExtended | kAltHeld | flags);
    };
    const auto release = [&] {
        SendMessageW(h, WM_SYSKEYUP, VK_CONTROL, 1 | 0x1D << 16 | kReleased);
        SendMessageW(h, WM_KEYUP, VK_MENU, 1 | 0x38 << 16 | kExtended | kReleased);
    };
    w.set_text_input(true);
    press(0);
    check(!w.key_down(re::kVkControl) && w.key_down(re::kVkMenu), "AltGr is Alt without Ctrl");
    press(kRepeated);
    SendMessageW(h, WM_KEYDOWN, '8', 1 | 0x09 << 16 | kAltHeld);
    SendMessageW(h, WM_CHAR, '[', 1 | 0x09 << 16 | kAltHeld);
    SendMessageW(h, WM_KEYUP, '8', 1 | 0x09 << 16 | kReleased);
    release();
    cases::check_events(w, "down 18, repeat 18, text 91, up 18", "one [, no Ctrl and no 8");
    check(w.take_text() == "[", "take_text() has it too");

    w.set_text_input(false);
    press(0);
    SendMessageW(h, WM_KEYDOWN, 'W', 1 | kAltHeld);
    const std::vector<re::WindowEvent> events = w.take_events();
    check(cases::to_text(events) == "down 18, down 87" && !events.back().ctrl, "without text input W stays a key");
    release();
    SendMessageW(h, WM_KEYUP, 'W', 1 | kReleased);
    w.take_events();

    SendMessageW(h, WM_KEYDOWN, VK_CONTROL, 1 | 0x1D << 16);
    SendMessageW(h, WM_KEYDOWN, '8', 1 | 0x09 << 16);
    check(w.key_down(re::kVkControl) && w.take_events().back().ctrl, "a real Ctrl stays");
}

RE_TEST(win32_window_surrogates) {
    Window w("anvil test", 320, 240, never_shown(cases::with_events()));
    w.set_text_input(true);
    SendMessageW(w.handle(), WM_CHAR, 0xD83D, 1);
    SendMessageW(w.handle(), WM_CHAR, 0xDE00, 1);
    cases::check_events(w, "text 128512", "two UTF-16 units are one code point");
    check(w.take_text() == "\xF0\x9F\x98\x80", "take_text() has it as UTF-8");
}

RE_TEST(win32_window_modal_loops_release_keys) {
    // Dragging the frame or opening the system menu takes the keyboard, the KeyUp never arrives.
    Window w("anvil test", 320, 240, never_shown(cases::with_events()));
    SendMessageW(w.handle(), WM_KEYDOWN, 'W', 1);
    SendMessageW(w.handle(), WM_ENTERSIZEMOVE, 0, 0);
    check(!w.key_down('W'), "no key stays held");
    cases::check_events(w, "down 87, up 87", "the game is told");
}

RE_TEST(win32_window_hook_and_handle_message) {
    Window w("anvil test", 320, 240, never_shown());
    std::vector<UINT> seen;
    w.set_event_hook([&](const void* p) {
        const MSG& msg = *static_cast<const MSG*>(p);
        check(msg.hwnd == w.handle(), "the hook gets the window");
        seen.push_back(msg.message);
        return msg.message == WM_KEYDOWN && msg.wParam == 'A';
    });
    w.handle_message(WM_KEYDOWN, 'A', 1);
    w.handle_message(WM_KEYDOWN, 'B', 1);
    check(!w.key_down('A') && w.key_down('B'), "true: the window ignores the message");
    seen.clear();
    w.set_client_size(400, 300);
    SendMessageW(w.handle(), WM_KILLFOCUS, 0, 0);
    const auto saw = [&](UINT msg) { return std::find(seen.begin(), seen.end(), msg) != seen.end(); };
    check(saw(WM_SIZE) && saw(WM_KILLFOCUS), "also messages that pass no message loop");
}

RE_TEST(win32_window_exceptions) {
    Window w("anvil test", 320, 240, never_shown());
    const auto pump_throws = [&](const std::string& expected) {
        try {
            w.pump_messages();
        } catch (const std::runtime_error& e) {
            return expected == e.what();
        }
        return false;
    };
    w.set_event_hook([](const void* p) -> bool {
        if (static_cast<const MSG*>(p)->message == WM_APP) throw std::runtime_error("hook");
        return false;
    });
    SendMessageW(w.handle(), WM_APP, 0, 0);
    check(pump_throws("hook"), "of the hook, sent message");
    PostMessageW(w.handle(), WM_APP, 0, 0);
    check(pump_throws("hook"), "of the hook, posted message");
    w.set_paint([] { throw std::runtime_error("paint"); });
    SendMessageW(w.handle(), WM_PAINT, 0, 0);
    check(pump_throws("paint"), "of the paint callback");
    w.set_close_query([]() -> bool { throw std::runtime_error("query"); });
    check(SendMessageW(w.handle(), WM_QUERYENDSESSION, 0, 0) != 0, "a broken close query does not stop Windows");
    check(pump_throws("query"), "of the close query");
    check(w.pump_messages(), "each one is thrown once, the window is still open");
}

RE_TEST(win32_window_end_of_session) {
    Window w("anvil test", 320, 240, never_shown());
    bool answer = false;
    w.set_close_query([&] { return answer; });
    check(SendMessageW(w.handle(), WM_QUERYENDSESSION, 0, 0) == 0 && w.pump_messages(), "the game may refuse");
    answer = true;
    check(SendMessageW(w.handle(), WM_QUERYENDSESSION, 0, 0) != 0, "or agree");
    SendMessageW(w.handle(), WM_ENDSESSION, TRUE, 0);
    check(!w.pump_messages(), "then the window is closed");
}

RE_TEST(win32_window_second_after_first) {
    {
        Window first("anvil test", 320, 240, never_shown());
        PostMessageW(first.handle(), WM_CLOSE, 0, 0);
        check(!first.pump_messages() && first.handle() != nullptr, "closed, the handle lives until the destructor");
    }
    Window second("anvil test", 320, 240, never_shown());
    check(second.pump_messages() && second.pump_messages(), "the next window of the thread is open");
    DestroyWindow(second.handle());
    check(!second.pump_messages() && second.handle() == nullptr, "destroyed by other code: closed");
}

RE_TEST(win32_window_background) {
    const Background background;
    const HWND front = GetForegroundWindow();
    Window w("anvil test", 256, 224);
    w.pump_messages();
    check(w.background() && w.width() == 256 && w.height() == 224, "background mode with the size asked for");
    check(IsWindowVisible(w.handle()) != FALSE, "shown for Windows");
    check(!on_a_monitor(w), "but on no monitor");
    check(GetForegroundWindow() != w.handle() && GetActiveWindow() != w.handle(), "never in front, never active");
    check(front != w.handle(), "nor before");
    w.set_client_size(640, 480);
    w.set_mode(WindowMode::Borderless);
    check(w.width() == 640 && w.mode() == WindowMode::Borderless && !on_a_monitor(w), "sizes and modes leave it there");
    check(!w.minimized(), "never minimised");
    SendMessageW(w.handle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
    SendMessageW(w.handle(), WM_SETFOCUS, 0, 0);
    w.set_mouse_confined(true);
    re::Rect clip = {};
    check(!w.clip_rect(clip) && GetCapture() != w.handle(), "it never takes the mouse");
    SendMessageW(w.handle(), WM_CLOSE, 0, 0);
    check(!w.pump_messages(), "the close button ends it");
}

RE_TEST(win32_window_reveal) {
    const Background background;
    Window w("anvil test", 120, 40);
    w.pump_messages();
    SendMessageW(w.handle(), WM_SYSCOMMAND, SC_RESTORE, 0);
    const bool shown = on_a_monitor(w);
    const bool in_front = GetForegroundWindow() == w.handle();
    SendMessageW(w.handle(), WM_CLOSE, 0, 0);
    check(shown && !in_front, "a click on the taskbar button brings it onto a monitor, without the focus");
    check(!on_a_monitor(w) && w.pump_messages(), "its close button sends it away again, the run goes on");
    SendMessageW(w.handle(), WM_CLOSE, 0, 0);
    check(!w.pump_messages(), "away, it closes");
}

RE_TEST(win32_window_modes) {
    on_own_desktop([] {
        Window w("anvil test", 640, 480);
        w.pump_messages();
        const RECT before = window_rect(w);
        const RECT screen = monitor_of(w).rcMonitor;
        check(IsWindowVisible(w.handle()) != FALSE && same(before, w.planned_rect()), "shown at " + to_text(before));
        for (const WindowMode mode : {WindowMode::Borderless, WindowMode::Exclusive}) {
            w.set_mode(mode);
            w.pump_messages();
            const RECT full = window_rect(w);
            check(EqualRect(&full, &screen) != FALSE, "covers the monitor: " + to_text(full));
            check(w.width() == screen.right - screen.left, "without a frame");
        }
        check(w.take_resized(), "the new size is told");
        w.set_mode(WindowMode::Windowed);
        w.pump_messages();
        RECT after = window_rect(w);
        check(EqualRect(&after, &before) != FALSE && w.width() == 640, "back to " + to_text(after));

        ShowWindow(w.handle(), SW_MAXIMIZE);
        w.set_mode(WindowMode::Borderless);
        w.set_mode(WindowMode::Windowed);
        check(IsZoomed(w.handle()) != FALSE, "a maximised window comes back maximised");
        w.set_client_size(640, 480);
        after = window_rect(w);
        check(!IsZoomed(w.handle()) && w.width() == 640 && EqualRect(&after, &before) != FALSE,
              "a new size ends that: " + to_text(after));

        ShowWindow(w.handle(), SW_MINIMIZE);
        check(w.minimized(), "minimised");
        w.set_mode(WindowMode::Borderless);
        const RECT full = window_rect(w);
        check(!w.minimized() && EqualRect(&full, &screen) != FALSE, "full screen from minimised");
    });
}

RE_TEST(win32_window_renderer_exclusive) {
    on_own_desktop([] {
        WindowOptions options;
        options.renderer_exclusive = true;
        Window w("anvil test", 640, 480, options);
        w.set_mode(WindowMode::Exclusive);
        const RECT r = window_rect(w), screen = monitor_of(w).rcMonitor;
        check(r.left == screen.left && r.top == screen.top, "at the origin of the monitor");
        check((GetWindowLongW(w.handle(), GWL_STYLE) & WS_CAPTION) == 0, "a popup without a frame");
    });
}

RE_TEST(win32_window_tile) {
    on_own_desktop([] {
        const re::Rect place = {40, 30, 440, 330};
        WindowOptions options;
        options.tile = &place;
        Window w("anvil test", 1280, 720, options);
        check(same(window_rect(w), place), "exactly the tile: " + to_text(window_rect(w)));
        check(GetActiveWindow() != w.handle(), "it does not take the focus");
        w.set_mode(WindowMode::Borderless);
        SendMessageW(w.handle(), WM_SYSKEYDOWN, VK_RETURN, 1 | kAltHeld);
        w.set_client_size(100, 100);
        check(w.mode() == WindowMode::Windowed && same(window_rect(w), place), "nothing changes it");
    });
}

RE_TEST(win32_window_paint) {
    on_own_desktop([] {
        Window w("anvil test", 320, 240);
        int painted = 0;
        w.set_paint([&] { ++painted; });
        w.pump_messages();
        painted = 0;
        w.pump_messages();
        check(painted == 0, "not without a reason");
        w.set_client_size(400, 300);
        w.pump_messages();
        check(painted == 1, "once for a new size (" + std::to_string(painted) + ")");
    });
}
