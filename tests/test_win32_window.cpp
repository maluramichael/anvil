// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Window on Win32. No test shows a window on the screen of the user or takes the focus: the windows are never shown, in
// background mode, or on a desktop of their own (win32_window_modes). Only win32_window_reveal has a small window on
// the screen for a moment, without the focus. No test changes the display mode: DisplayRecorder takes the calls.
// Without a driver the OpenGL tests say so; ANVIL_TEST_GL=1 makes that a failure.
#include <windows.h>

#include <GL/gl.h>  // only types and constants: the functions come from gl_proc()

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "display_switch.h"
#include "gdi_picture.h"
#include "re/background.h"
#include "re/perf.h"
#include "re/test.h"
#include "re/viewport.h"
#include "re/window.h"
#include "window/sample.h"
#include "window_cases.h"

using re::DisplayMode;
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

// Takes the place of the call that sets the display mode and writes down what the window asks for: "1280x960", "back".
class DisplayRecorder {
public:
    explicit DisplayRecorder(LONG answer = DISP_CHANGE_SUCCESSFUL) {
        calls.clear();
        answer_ = answer;
        before_ = re::win32::exchange_display_switch(record);
    }
    ~DisplayRecorder() { re::win32::exchange_display_switch(before_); }
    DisplayRecorder(const DisplayRecorder&) = delete;
    DisplayRecorder& operator=(const DisplayRecorder&) = delete;

    static std::string take() { return std::exchange(calls, {}); }

private:
    static LONG record(const wchar_t* device, DEVMODEW* mode, DWORD flags) {
        check(device && *device, "the display of the window is named");
        check(flags == DWORD(mode ? CDS_FULLSCREEN : 0), "a mode only for as long as the program runs");
        if (!calls.empty()) calls += ", ";
        calls += mode ? std::to_string(mode->dmPelsWidth) + "x" + std::to_string(mode->dmPelsHeight) : "back";
        return answer_;
    }

    static inline std::string calls;
    static inline LONG answer_ = 0;
    re::win32::DisplaySwitch before_;
};

std::string size_text(const DisplayMode& m) {
    return std::to_string(m.width) + "x" + std::to_string(m.height);
}

std::string to_text(const DisplayMode& m) {
    return size_text(m) + "@" + std::to_string(m.hz);
}

// A picture in memory a device context draws into.
class Canvas {
public:
    Canvas(int w, int h) : width_(w), dc_(CreateCompatibleDC(nullptr)) {
        BITMAPINFO info = {};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        void* bits = nullptr;
        bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        before_ = SelectObject(dc_, bitmap_);
        pixels_ = static_cast<std::uint32_t*>(bits);
        std::fill_n(pixels_, std::size_t(w) * std::size_t(h), kUntouched);
    }
    ~Canvas() {
        SelectObject(dc_, before_);
        DeleteObject(bitmap_);
        DeleteDC(dc_);
    }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    HDC dc() const { return dc_; }
    std::uint32_t* pixels() const { return pixels_; }
    // After GdiFlush().
    std::uint32_t at(int x, int y) const {
        return pixels_[std::size_t(y) * std::size_t(width_) + std::size_t(x)] & 0xFFFFFF;
    }

private:
    static constexpr std::uint32_t kUntouched = 0x00FF00FF;
    int width_;
    HDC dc_;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ before_ = nullptr;
    std::uint32_t* pixels_ = nullptr;
};

// 4 x 4 pixels, each one of its own colour.
std::vector<std::uint32_t> small_picture() {
    std::vector<std::uint32_t> pixels;
    for (std::uint32_t i = 0; i < 16; ++i) pixels.push_back(0xFF102030u + i * 0x0D0905u);
    return pixels;
}

// color_at(x, y) of an area of w x h that shows small_picture(): every pixel of the picture in the middle of its cell.
template <class ColorAt>
void check_cells(int w, int h, bool integer, const ColorAt& color_at, const std::string& what) {
    const std::vector<std::uint32_t> pixels = small_picture();
    const re::ViewRect r = re::fit_view(4, 4, w, h, integer);
    int wrong = 0;
    for (int i = 0; i < 16; ++i) {
        const int x = r.x + (2 * (i % 4) + 1) * r.w / 8, y = r.y + (2 * (i / 4) + 1) * r.h / 8;
        wrong += color_at(x, y) != (pixels[std::size_t(i)] & 0xFFFFFF);
    }
    check(wrong == 0, what + ": " + std::to_string(wrong) + " of 16 cells are wrong");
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

bool gl_required() {
    const char* const value = std::getenv("ANVIL_TEST_GL");
    return value && *value && std::string(value) != "0";
}

// Window with OpenGL, nullptr without a driver for it.
std::unique_ptr<Window> gl_window(const re::GlConfig& config, const WindowOptions& options) {
    try {
        return std::make_unique<Window>("anvil test", 320, 240, config, options);
    } catch (const std::runtime_error& e) {
        check(!gl_required(), std::string("OpenGL not tested here: ") + e.what());
        return nullptr;
    }
}

template <class Function>
Function gl_function(const char* name) {
    void* const address = Window::gl_proc(name);
    if (!address) throw std::runtime_error(std::string("OpenGL function missing: ") + name);
    return reinterpret_cast<Function>(address);
}
#define ANVIL_GL(name) gl_function<decltype(&(name))>(#name)

// Clears a framebuffer object to a colour and gives back one pixel of it, 0xAABBGGRR.
std::uint32_t cleared_pixel(float red, float green, float blue) {
    constexpr GLenum kFramebuffer = 0x8D40, kColorAttachment = 0x8CE0, kComplete = 0x8CD5;
    GLuint texture = 0, frame = 0;
    ANVIL_GL(glGenTextures)(1, &texture);
    ANVIL_GL(glBindTexture)(GL_TEXTURE_2D, texture);
    ANVIL_GL(glTexImage2D)(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl_function<void(APIENTRY*)(GLsizei, GLuint*)>("glGenFramebuffers")(1, &frame);
    gl_function<void(APIENTRY*)(GLenum, GLuint)>("glBindFramebuffer")(kFramebuffer, frame);
    gl_function<void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint)>("glFramebufferTexture2D")(
        kFramebuffer, kColorAttachment, GL_TEXTURE_2D, texture, 0);
    check(gl_function<GLenum(APIENTRY*)(GLenum)>("glCheckFramebufferStatus")(kFramebuffer) == kComplete, "framebuffer");
    ANVIL_GL(glClearColor)(red, green, blue, 1.0f);
    ANVIL_GL(glClear)(GL_COLOR_BUFFER_BIT);
    std::uint32_t pixel = 0;
    ANVIL_GL(glReadPixels)(2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    check(ANVIL_GL(glGetError)() == GL_NO_ERROR, "no OpenGL error");
    return pixel;
}

template <class Error>
std::string message_of(const std::function<void()>& call) {
    try {
        call();
    } catch (const Error& e) {
        return e.what();
    }
    return {};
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
    const DisplayRecorder display;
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
    const DisplayRecorder display;
    on_own_desktop([] {
        WindowOptions options;
        options.renderer_exclusive = true;
        Window w("anvil test", 640, 480, options);
        w.set_mode(WindowMode::Exclusive);
        const RECT r = window_rect(w), screen = monitor_of(w).rcMonitor;
        check(r.left == screen.left && r.top == screen.top, "at the origin of the monitor");
        check((GetWindowLongW(w.handle(), GWL_STYLE) & WS_CAPTION) == 0, "a popup without a frame");
        w.set_exclusive_size(640, 480);
        SendMessageW(w.handle(), WM_ACTIVATEAPP, FALSE, 0);
        check(!w.minimized(), "the window does not minimise itself");
        SendMessageW(w.handle(), WM_ACTIVATEAPP, TRUE, 0);
        w.pump_messages();
        w.set_mode(WindowMode::Windowed);
        check(DisplayRecorder::take().empty() && w.exclusive_width() == 0, "the display is the renderer's");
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

// ---- Exclusive full screen ----

RE_TEST(win32_window_choose_mode) {
    const std::vector<DisplayMode> modes = {{2560, 1440, 144}, {2560, 1440, 60}, {1920, 1080, 144}, {1920, 1080, 60},
                                            {1280, 960, 75},   {1280, 960, 60},  {1024, 768, 85},   {800, 600, 0},
                                            {640, 480, 75},    {640, 480, 72}};
    const auto choose = [&](int w, int h, int hz) { return to_text(re::win32::choose_mode(modes, w, h, hz)); };
    check(choose(1920, 1080, 144) == "1920x1080@144", "the rate of the desktop");
    check(choose(1920, 1080, 120) == "1920x1080@60", "not above it");
    check(choose(1280, 1024, 60) == "1280x960@60", "the closest size");
    check(choose(640, 480, 60) == "640x480@72", "all are above it: the lowest");
    check(choose(800, 600, 60) == "800x600@0", "an unknown rate is better than none");
    check(choose(1920, 1080, 0) == "1920x1080@60", "a desktop with an unknown rate: the lowest");
    check(choose(9999, 9999, 60) == "2560x1440@60" && choose(1, 1, 75) == "640x480@75", "outside the list");
    check(to_text(re::win32::choose_mode({{800, 600, 60}, {1000, 600, 60}}, 900, 600, 60)) == "1000x600@60",
          "equally close: the larger one");
    check(to_text(re::win32::choose_mode({}, 640, 480, 60)) == "0x0@0", "no modes");

    const auto multiple = [&](int w, int h, const DisplayMode& desktop) {
        return to_text(re::win32::choose_multiple(modes, w, h, desktop));
    };
    check(multiple(640, 480, {2560, 1440, 144}) == "1280x960@75", "the largest whole multiple of the picture");
    check(multiple(640, 480, {1024, 768, 60}) == "640x480@72", "not larger than the desktop");
    check(multiple(320, 200, {2560, 1440, 144}) == "0x0@0", "none is a mode");
    check(multiple(0, 0, {2560, 1440, 144}) == "0x0@0", "no picture");
}

RE_TEST(win32_window_modes_pass_the_driver) {
    // CDS_TEST asks the driver and changes nothing.
    const std::vector<DisplayMode> modes = Window::display_modes();
    if (modes.empty()) return;  // a session without a screen
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    const DisplayMode small = re::win32::choose_mode(modes, 640, 480, 60);
    mode.dmPelsWidth = DWORD(small.width), mode.dmPelsHeight = DWORD(small.height), mode.dmBitsPerPel = 32;
    if (small.hz > 0) mode.dmFields |= DM_DISPLAYFREQUENCY, mode.dmDisplayFrequency = DWORD(small.hz);
    const LONG answer = ChangeDisplaySettingsExW(nullptr, &mode, nullptr, CDS_TEST, nullptr);
    check(answer == DISP_CHANGE_SUCCESSFUL, "the driver takes " + to_text(small) + ": " + std::to_string(answer));
}

RE_TEST(win32_window_exclusive) {
    const std::vector<DisplayMode> modes = Window::display_modes();
    if (modes.empty()) return;
    const DisplayRecorder display;
    const std::string largest = size_text(modes.front()), smallest = size_text(modes.back());
    on_own_desktop([&] {
        Window w("anvil test", 640, 480);
        w.pump_messages();
        const HWND h = w.handle();
        const RECT before = window_rect(w);
        w.set_exclusive_size(modes.back().width, modes.back().height);
        w.set_fullscreen_kind(WindowMode::Exclusive);
        check(DisplayRecorder::take().empty() && w.exclusive_width() == 0, "a window leaves the display alone");
        w.handle_message(WM_ACTIVATEAPP, TRUE, 0);
        w.handle_message(WM_SYSKEYDOWN, VK_RETURN, 1 | kAltHeld);
        check(DisplayRecorder::take() == smallest, "Alt+Enter sets the mode");
        check(w.exclusive_width() == modes.back().width && w.exclusive_height() == modes.back().height, "and tells it");

        w.handle_message(WM_ACTIVATEAPP, FALSE, 0);
        check(DisplayRecorder::take() == "back" && w.minimized() && w.exclusive_width() == 0,
              "another program in front: the desktop has its mode, the window is minimised");
        check(w.mode() == WindowMode::Exclusive, "the mode of the window stays");
        w.pump_messages();
        w.handle_message(WM_ACTIVATEAPP, FALSE, 0);
        w.handle_message(WM_ACTIVATEAPP, TRUE, 0);
        check(DisplayRecorder::take().empty(), "nothing inside the activation");
        w.pump_messages();
        check(DisplayRecorder::take() == smallest && !w.minimized() && w.exclusive_width() > 0,
              "after it the mode is set again");
        w.pump_messages();
        w.handle_message(WM_ACTIVATE, WA_ACTIVE, 0);
        w.pump_messages();
        check(DisplayRecorder::take().empty(), "and only once");

        w.set_exclusive_size(modes.front().width, modes.front().height);
        check(DisplayRecorder::take() == largest, "a new size counts at once");
        w.set_mode(WindowMode::Borderless);
        check(DisplayRecorder::take() == "back" && w.exclusive_width() == 0, "borderless: the desktop's mode");
        w.set_mode(WindowMode::Exclusive);
        w.set_mode(WindowMode::Windowed);
        check(DisplayRecorder::take() == largest + ", back", "the window: the desktop's mode");
        const RECT after = window_rect(w);
        check(EqualRect(&after, &before) != FALSE, "and the old place: " + to_text(after));

        w.set_mode(WindowMode::Exclusive);
        DisplayRecorder::take();
        SendMessageW(h, WM_CLOSE, 0, 0);
        check(!w.pump_messages() && DisplayRecorder::take().empty(), "closed, the window is still there");
    });
    check(DisplayRecorder::take() == "back", "the destructor gives the display back");
}

RE_TEST(win32_window_exclusive_left_at_once) {
    const DisplayRecorder display;
    on_own_desktop([] {
        Window w("anvil test", 640, 480);
        w.pump_messages();
        w.handle_message(WM_ACTIVATEAPP, FALSE, 0);
        w.set_mode(WindowMode::Exclusive);
        check(DisplayRecorder::take().empty(), "not while another program is in front");
        w.handle_message(WM_ACTIVATEAPP, TRUE, 0);
        w.handle_message(WM_ACTIVATEAPP, FALSE, 0);
        ShowWindow(w.handle(), SW_SHOWMINNOACTIVE);
        w.pump_messages();
        check(DisplayRecorder::take().empty() && w.minimized(), "left again before the message came");
    });
}

RE_TEST(win32_window_exclusive_refused) {
    const std::vector<DisplayMode> modes = Window::display_modes();
    if (modes.empty()) return;
    const DisplayRecorder display(DISP_CHANGE_BADMODE);
    on_own_desktop([&] {
        Window w("anvil test", 640, 480);
        w.handle_message(WM_ACTIVATEAPP, TRUE, 0);
        w.set_exclusive_size(modes.back().width, modes.back().height);
        w.set_mode(WindowMode::Exclusive);
        const RECT full = window_rect(w), screen = monitor_of(w).rcMonitor;
        check(w.mode() == WindowMode::Exclusive && w.exclusive_width() == 0, "the choice stays, no mode is set");
        check(EqualRect(&full, &screen) != FALSE, "it covers the monitor as it is");
        w.pump_messages();
        w.handle_message(WM_ACTIVATEAPP, FALSE, 0);
        check(!w.minimized(), "without a mode of its own it stays");
        w.handle_message(WM_ACTIVATEAPP, TRUE, 0);
        w.pump_messages();
        check(DisplayRecorder::take() == size_text(modes.back()), "asked once, not with every activation");
    });
}

RE_TEST(win32_window_exclusive_only_recorded) {
    const DisplayRecorder display;
    const Background background;
    Window w("anvil test", 640, 480);
    w.handle_message(WM_ACTIVATEAPP, TRUE, 0);
    w.set_mode(WindowMode::Exclusive);
    w.set_exclusive_size(640, 480);
    w.pump_messages();
    check(w.mode() == WindowMode::Exclusive && w.exclusive_width() == 0, "recorded");
    check(DisplayRecorder::take().empty(), "background mode never changes the display");
}

// ---- Picture ----

RE_TEST(win32_window_picture) {
    const std::vector<std::uint32_t> pixels = small_picture();
    const re::win32::Picture picture = {pixels.data(), 4, 4};
    std::vector<std::uint32_t> backdrop;
    for (const bool integer : {true, false}) {
        for (const SIZE size : {SIZE{470, 350}, SIZE{200, 330}, SIZE{64, 64}, SIZE{3, 3}}) {
            const int w = int(size.cx), h = int(size.cy);
            const std::string what = std::to_string(w) + "x" + std::to_string(h) + (integer ? " whole" : " fitted");
            const Canvas black(w, h), blurred(w, h);
            re::win32::draw_picture(black.dc(), picture, {w, h, integer, false}, nullptr, backdrop);
            re::win32::draw_picture(blurred.dc(), picture, {w, h, integer, true}, nullptr, backdrop);
            GdiFlush();
            if (w >= 4) {
                check_cells(w, h, integer, [&](int x, int y) { return black.at(x, y); }, what);
                check_cells(w, h, integer, [&](int x, int y) { return blurred.at(x, y); }, what + " blurred");
            }
            const re::ViewRect r = re::fit_view(4, 4, w, h, integer);
            int not_black = 0, not_blurred = 0;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) continue;
                    not_black += black.at(x, y) != 0;
                    not_blurred += blurred.at(x, y) == 0 || blurred.at(x, y) == 0xFF00FF;
                }
            }
            check(not_black == 0 && not_blurred == 0, what + ": the borders are black or blurred");
        }
    }
}

RE_TEST(win32_window_picture_panel) {
    re::perf::Display perf;
    perf.set_level(re::perf::Level::Detailed);
    const std::vector<std::uint32_t> pixels = small_picture();
    std::vector<std::uint32_t> backdrop;
    constexpr int kW = 900, kH = 720;
    const re::perf::Image* panel = perf.image(kW, kH);
    check(panel != nullptr, "a panel");
    if (!panel) return;
    const Canvas with(kW, kH), without(kW, kH);
    const re::win32::View view = {kW, kH, true, true};
    re::win32::draw_picture(with.dc(), {pixels.data(), 4, 4}, view, panel, backdrop);
    re::win32::draw_picture(without.dc(), {pixels.data(), 4, 4}, view, nullptr, backdrop);
    GdiFlush();
    int changed = 0, wrong = 0;
    const std::vector<std::uint32_t> plain(without.pixels(), without.pixels() + kW * kH);
    re::perf::blend(*panel, without.pixels(), kW, kH, kW);
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            wrong += with.at(x, y) != without.at(x, y);
            changed += with.at(x, y) != (plain[std::size_t(y) * kW + std::size_t(x)] & 0xFFFFFF);
        }
    }
    check(changed > 0 && wrong == 0, "the panel lies over the finished picture: " + std::to_string(wrong) + " wrong");
}

RE_TEST(win32_window_present) {
    on_own_desktop([] {
        Window w("anvil test", 470, 350);
        w.pump_messages();
        const std::vector<std::uint32_t> pixels = small_picture();
        const auto color_at = [&](int x, int y) {
            const HDC dc = GetDC(w.handle());
            const COLORREF c = GetPixel(dc, x, y);
            ReleaseDC(w.handle(), dc);
            return c == CLR_INVALID ? 0xFFFFFFFFu
                                    : std::uint32_t(GetRValue(c)) << 16 | GetGValue(c) << 8 | GetBValue(c);
        };
        w.present(nullptr, 4, 4);
        w.present(pixels.data(), 0, 4);
        w.present(pixels.data(), 4, 4);
        check(color_at(235, 175) != 0xFFFFFFFFu, "the window can be read");
        for (const bool integer : {true, false}) {
            w.set_presentation(integer, false);
            w.present(pixels.data(), 4, 4);
            check_cells(470, 350, integer, color_at, integer ? "whole" : "fitted");
            check(color_at(0, 175) == 0, "black borders");
            // The way back uses the same rectangle.
            w.handle_message(WM_MOUSEMOVE, 0, MAKELPARAM(235, 175));
            int x = 0, y = 0;
            w.mouse_in(4, 4, x, y);
            check(color_at(235, 175) == (pixels[std::size_t(y) * 4 + std::size_t(x)] & 0xFFFFFF), "mouse_in() fits");
        }
        w.set_presentation(true, true);
        w.present(pixels.data(), 4, 4);
        check(color_at(0, 175) != 0, "blurred borders");

        re::perf::Display perf;
        perf.set_level(re::perf::Level::Small);
        perf.set_corner(re::perf::Corner::TopLeft);
        const std::vector<std::uint32_t> white(470 * 350, 0xFFFFFFFFu);
        w.set_overlay(&perf);
        w.present(white.data(), 470, 350);
        check(color_at(4, 4) != 0xFFFFFF && color_at(400, 300) == 0xFFFFFF, "the panel lies on the picture");
        w.set_overlay(nullptr);
        w.present(white.data(), 470, 350);
        check(color_at(4, 4) == 0xFFFFFF, "no display, no panel");
    });
}

RE_TEST(win32_window_sample) {
    const std::vector<DisplayMode> modes = Window::display_modes();
    if (modes.empty()) return;
    const DisplayRecorder display;
    on_own_desktop([&] {
        window_sample::Sample sample;
        Window& w = sample.window();
        w.set_exclusive_size(modes.back().width, modes.back().height);
        w.handle_message(WM_ACTIVATEAPP, TRUE, 0);
        check(sample.frame() && DisplayRecorder::take().empty(), "starts in a window");
        const auto press = [&](int key) {
            w.handle_message(WM_KEYDOWN, std::uintptr_t(key), 1);
            w.handle_message(WM_KEYUP, std::uintptr_t(key), 1 | kReleased);
            return sample.frame();
        };
        w.handle_message(WM_SYSKEYDOWN, VK_RETURN, 1 | kAltHeld);
        check(sample.frame() && w.mode() == WindowMode::Exclusive, "Alt+Enter: exclusive");
        w.handle_message(WM_ACTIVATEAPP, FALSE, 0);
        check(sample.frame() && w.minimized(), "it goes on while it is away");
        w.handle_message(WM_ACTIVATEAPP, TRUE, 0);
        check(sample.frame() && !w.minimized(), "and comes back");
        const std::string mode = size_text(modes.back());
        check(DisplayRecorder::take() == mode + ", back, " + mode, "the display follows");
        check(press('2') && w.mode() == WindowMode::Borderless, "2: borderless");
        check(press('3') && w.mode() == WindowMode::Exclusive, "3: exclusive");
        check(press('1') && w.mode() == WindowMode::Windowed, "1: window");
        check(press('I') && press('B'), "other presentations");
        check(DisplayRecorder::take() == "back, " + mode + ", back", "the display follows the keys");
        check(!press(VK_ESCAPE), "Esc ends it");
    });
}

RE_TEST(win32_window_gl) {
    const std::unique_ptr<Window> w = gl_window({}, never_shown());
    if (!w) return;
    check(w->gl_context() != nullptr && w->width() == 320, "window with a context");
    check(Window::gl_proc("glGetIntegerv") != nullptr, "a function of OpenGL 1.1");
    check(Window::gl_proc("glNoSuchFunction") == nullptr, "an unknown function");
    check(cleared_pixel(1.0f, 0.0f, 0.2f) == 0xFF3300FF, "clear and read back");
    w->set_vsync(true);
    w->set_vsync(false);
    w->swap();
    const std::unique_ptr<Window> other = gl_window({}, never_shown());
    w->make_current();
    check(cleared_pixel(0.0f, 1.0f, 0.0f) == 0xFF00FF00, "current again after a second window");
    const std::uint32_t pixel = 0;
    check(!message_of<std::logic_error>([&] { w->present(&pixel, 1, 1); }).empty(), "present() is refused");
}
RE_TEST(win32_window_gl_fixed_function) {
    const std::unique_ptr<Window> w = gl_window(re::GlConfig{2, 1, false}, never_shown());
    if (!w) return;
    check(ANVIL_GL(glGetString)(GL_VERSION) != nullptr, "a version");
    const auto begin = ANVIL_GL(glBegin);
    const auto end = ANVIL_GL(glEnd);  // looked up before glBegin: the driver may call OpenGL for the answer
    begin(GL_TRIANGLES);
    end();
    const GLenum error = ANVIL_GL(glGetError)();
    check(error == GL_NO_ERROR, "the old pipeline is there, error " + std::to_string(error));
}
RE_TEST(win32_window_gl_background) {
    re::GlConfig config;
    config.background = true;
    const std::unique_ptr<Window> w = gl_window(config, {});
    if (!w) return;
    check(w->background() && !on_a_monitor(*w), "GlConfig::background: off the screen without the variable");
    check(w->set_vsync(true), "vertical sync stays off, the answer is true");
    w->swap();
    check(w->pump_messages(), "it runs");
}
RE_TEST(win32_window_gl_shown) {
    on_own_desktop([] {
        // Another desktop has no driver, only the software renderer of Windows.
        const std::unique_ptr<Window> w = gl_window(re::GlConfig{1, 1, false}, {});
        if (!w) return;
        for (const WindowMode mode : {WindowMode::Windowed, WindowMode::Borderless}) {
            w->set_mode(mode);
            w->pump_messages();
            ANVIL_GL(glViewport)(0, 0, w->width(), w->height());
            ANVIL_GL(glClearColor)(0.0f, 0.0f, 1.0f, 1.0f);
            ANVIL_GL(glClear)(GL_COLOR_BUFFER_BIT);
            w->swap();
            ANVIL_GL(glReadBuffer)(GL_FRONT);
            std::uint32_t pixel = 0;
            ANVIL_GL(glReadPixels)(w->width() - 1, w->height() - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
            check((pixel & 0xFFFFFF) == 0xFF0000, "swap() shows the picture up to the corner");
        }
    });
}
RE_TEST(win32_window_gl_refused) {
    const std::string refused =
        message_of<std::runtime_error>([] { const Window w("anvil test", 320, 240, re::GlConfig{99, 0}); });
    check(refused.find("OpenGL") != std::string::npos, "a version nobody has: " + refused);
    Window plain("anvil test", 320, 240, never_shown());
    check(plain.gl_context() == nullptr, "no context without GlConfig");
    check(!message_of<std::logic_error>([&] { plain.swap(); }).empty(), "swap() is refused");
    check(!message_of<std::logic_error>([&] { plain.make_current(); }).empty(), "make_current() is refused");
    check(!message_of<std::logic_error>([&] { plain.set_vsync(true); }).empty(), "set_vsync() is refused");
}

RE_TEST(win32_window_size_choice) {
    auto options = never_shown();
    options.window_size = {640, 480};
    Window w("anvil size test", 420, 300, options);
    check(w.width() == 640 && w.height() == 480, "startup applies the explicit client pixel size");
    w.set_mode(WindowMode::Borderless);
    check(w.set_window_size({720, 480}), "fullscreen accepts a deferred choice");
    check(w.width() == 640 && w.height() == 480, "the choice does not resize a fullscreen window");
    w.set_mode(WindowMode::Windowed);
    check(w.width() == 720 && w.height() == 480, "return to windowed applies the new choice");
    check(!w.set_window_size({16000, 16000}), "reject a size larger than the display");
    check(w.width() == 720 && w.height() == 480, "keep the previous dimensions after rejection");

    RECT drag = {};
    GetWindowRect(w.handle(), &drag);
    SendMessageW(w.handle(), WM_ENTERSIZEMOVE, 0, 0);
    SendMessageW(w.handle(), WM_SIZING, WMSZ_RIGHT, reinterpret_cast<LPARAM>(&drag));
    w.set_client_size(500, 300);
    SendMessageW(w.handle(), WM_EXITSIZEMOVE, 0, 0);
    check(w.take_window_size_reset(), "dragging the frame returns to Automatic");
    check(w.set_window_size({}), "sync Automatic from the menu");
    check(w.width() == 500 && w.height() == 300, "Automatic keeps the freshly dragged size");
}
