// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// SDL window and audio output with the SDL dummy drivers: no screen and no sound card needed. The test forces the dummy
// drivers itself, so running it on a desktop never opens a window or plays a sound.
// OpenGL needs a real video driver (the dummy driver has none): sdl_window_gl uses it in background mode, so the window
// stays hidden, and reports it if there is no OpenGL. ANVIL_TEST_GL=1 makes that a failure and also runs
// sdl_window_gl_shown, which shows a window (CI: under xvfb).
#include <SDL.h>
#include <SDL_opengl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "audio_output_cases.h"
#include "re/file.h"
#include "re/perf.h"
#include "re/sdl/audio_output.h"
#include "re/sdl/window.h"
#include "re/test.h"
#include "re/vk.h"
#include "window_cases.h"

using re::test::check;

// Wheel and text events go straight into the window: sdl2-compat (SDL2 on top of SDL3, what Homebrew installs as sdl2)
// does not carry preciseY and the text through SDL_PushEvent. Events from a real device are not affected.
namespace re::sdl {
struct WindowTestAccess {
    static void handle(Window& w, const SDL_Event& e) { w.handle_event(&e); }
};
}  // namespace re::sdl

namespace {

void set_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    ::setenv(name, value, 1);
#endif
}

// Dummy drivers, and background mode on or off for the length of one test.
class Env {
public:
    explicit Env(bool background) {
        set_env("SDL_VIDEODRIVER", "dummy");
        set_env("SDL_AUDIODRIVER", "dummy");
        set_env("ANVIL_BACKGROUND", background ? "1" : "");
    }
    ~Env() { set_env("ANVIL_BACKGROUND", ""); }
};

void push_key(Uint32 type, SDL_Keycode key, Uint16 mod = 0) {
    SDL_Event e = {};
    e.type = type;
    e.key.keysym.sym = key;
    e.key.keysym.mod = mod;
    e.key.state = type == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
    SDL_PushEvent(&e);
}

void push_motion(int x, int y) {
    SDL_Event e = {};
    e.type = SDL_MOUSEMOTION;
    e.motion.x = x;
    e.motion.y = y;
    SDL_PushEvent(&e);
}

void send_wheel(re::sdl::Window& w, float notches, bool flipped = false) {
    SDL_Event e = {};
    e.type = SDL_MOUSEWHEEL;
    e.wheel.y = int(notches);
#if SDL_VERSION_ATLEAST(2, 0, 18)
    e.wheel.preciseY = notches;
#endif
    e.wheel.direction = flipped ? SDL_MOUSEWHEEL_FLIPPED : SDL_MOUSEWHEEL_NORMAL;
    re::sdl::WindowTestAccess::handle(w, e);
}

void send_text(re::sdl::Window& w, const char* utf8) {
    SDL_Event e = {};
    e.type = SDL_TEXTINPUT;
    SDL_strlcpy(e.text.text, utf8, sizeof(e.text.text));
    re::sdl::WindowTestAccess::handle(w, e);
}

std::vector<uint32_t> test_image(int w, int h) {
    std::vector<uint32_t> img(size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) img[size_t(y) * w + x] = x < w / 2 ? 0xffc80000u : 0xff0000c8u;
    return img;
}

bool close_to(int a, int b, int tolerance) {
    return a >= b - tolerance && a <= b + tolerance;
}

bool gl_required() {
    const char* v = std::getenv("ANVIL_TEST_GL");
    return v && *v && std::string(v) != "0";
}

// Window with OpenGL on the real video driver. nullptr without OpenGL, a failure only if ANVIL_TEST_GL asks for it.
std::unique_ptr<re::sdl::Window> gl_window(const re::sdl::GlConfig& config) {
#if defined(__APPLE__)
    set_env("SDL_VIDEODRIVER", "cocoa");
#elif defined(_WIN32)
    set_env("SDL_VIDEODRIVER", "windows");
#else
    set_env("SDL_VIDEODRIVER", "x11");
#endif
    try {
        return std::make_unique<re::sdl::Window>("anvil test", 640, 480, config);
    } catch (const std::runtime_error& e) {
        check(!gl_required(), std::string("OpenGL not tested here: ") + e.what());
        return nullptr;
    }
}

// The few functions the tests need, loaded through the window.
struct Gl {
    template <class F>
    static F load(const char* name) {
        void* address = re::sdl::Window::gl_proc(name);
        if (!address) throw std::runtime_error(std::string("OpenGL function missing: ") + name);
        return reinterpret_cast<F>(address);
    }
    void(APIENTRY* get_integer)(GLenum, GLint*) = load<void(APIENTRY*)(GLenum, GLint*)>("glGetIntegerv");
    GLenum(APIENTRY* get_error)() = load<GLenum(APIENTRY*)()>("glGetError");
    void(APIENTRY* viewport)(GLint, GLint, GLsizei,
                             GLsizei) = load<void(APIENTRY*)(GLint, GLint, GLsizei, GLsizei)>("glViewport");
    void(APIENTRY* clear_color)(GLfloat, GLfloat, GLfloat,
                                GLfloat) = load<void(APIENTRY*)(GLfloat, GLfloat, GLfloat, GLfloat)>("glClearColor");
    void(APIENTRY* clear)(GLbitfield) = load<void(APIENTRY*)(GLbitfield)>("glClear");
    void(APIENTRY* read_pixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) =
        load<void(APIENTRY*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)>("glReadPixels");
    PFNGLGENFRAMEBUFFERSPROC gen_framebuffers = load<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers");
    PFNGLBINDFRAMEBUFFERPROC bind_framebuffer = load<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    PFNGLGENRENDERBUFFERSPROC gen_renderbuffers = load<PFNGLGENRENDERBUFFERSPROC>("glGenRenderbuffers");
    PFNGLBINDRENDERBUFFERPROC bind_renderbuffer = load<PFNGLBINDRENDERBUFFERPROC>("glBindRenderbuffer");
    PFNGLRENDERBUFFERSTORAGEPROC renderbuffer_storage = load<PFNGLRENDERBUFFERSTORAGEPROC>("glRenderbufferStorage");
    PFNGLFRAMEBUFFERRENDERBUFFERPROC framebuffer_renderbuffer =
        load<PFNGLFRAMEBUFFERRENDERBUFFERPROC>("glFramebufferRenderbuffer");
    PFNGLCHECKFRAMEBUFFERSTATUSPROC check_framebuffer =
        load<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus");

    // Fills the current framebuffer with 0x3366cc and returns the pixel at x, y as 0xRRGGBB.
    uint32_t clear_and_read(int x, int y) const {
        clear_color(0.2f, 0.4f, 0.8f, 1.0f);
        clear(GL_COLOR_BUFFER_BIT);
        unsigned char p[4] = {};
        read_pixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
        return uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2];
    }
};

SDL_Keycode sdl_key(int vk) {
    switch (vk) {
        case re::kVkBack:
            return SDLK_BACKSPACE;
        case re::kVkReturn:
            return SDLK_RETURN;
        case re::kVkEscape:
            return SDLK_ESCAPE;
        case re::kVkShift:
            return SDLK_LSHIFT;
        case re::kVkControl:
            return SDLK_LCTRL;
        default:
            return SDLK_a + (vk - 'A');
    }
}

// What SDL sends for the input of tests/window_cases.h.
class SdlFeeder : public re::window_cases::WindowFeeder {
public:
    explicit SdlFeeder(re::sdl::Window& window) : window_(window) {}

    void key_down(int vk) override { key(SDL_KEYDOWN, sdl_key(vk), KMOD_NONE, false); }
    void key_repeat(int vk) override { key(SDL_KEYDOWN, sdl_key(vk), KMOD_NONE, true); }
    void key_up(int vk) override { key(SDL_KEYUP, sdl_key(vk), KMOD_NONE, false); }
    void alt_enter() override { key(SDL_KEYDOWN, SDLK_RETURN, KMOD_LALT, false); }
    void alt_enter_repeat() override { key(SDL_KEYDOWN, SDLK_RETURN, KMOD_LALT, true); }
    void text(int code_point) override {
        if (code_point < 32) return;  // SDL has no text for control codes
        std::string utf8;
        if (code_point < 0x80) {
            utf8 += char(code_point);
        } else if (code_point < 0x800) {
            utf8 += char(0xC0 | code_point >> 6);
            utf8 += char(0x80 | (code_point & 0x3F));
        } else {
            utf8 += char(0xE0 | code_point >> 12);
            utf8 += char(0x80 | (code_point >> 6 & 0x3F));
            utf8 += char(0x80 | (code_point & 0x3F));
        }
        send_text(window_, utf8.c_str());
    }
    void wheel(int notches) override { send_wheel(window_, float(notches)); }
    void move(int x, int y, int dx, int dy) override {
        SDL_Event e = {};
        e.type = SDL_MOUSEMOTION;
        e.motion.x = x, e.motion.y = y;
        e.motion.xrel = dx, e.motion.yrel = dy;
        re::sdl::WindowTestAccess::handle(window_, e);
    }
    void leave() override { window_event(SDL_WINDOWEVENT_LEAVE); }
    void button(int vk, bool down, int x, int y) override {
        SDL_Event e = {};
        e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        e.button.button = vk == re::kVkLButton   ? SDL_BUTTON_LEFT
                          : vk == re::kVkRButton ? SDL_BUTTON_RIGHT
                                                 : SDL_BUTTON_MIDDLE;
        e.button.x = x, e.button.y = y;
        re::sdl::WindowTestAccess::handle(window_, e);
    }
    void focus(bool gained) override {
        window_event(gained ? SDL_WINDOWEVENT_FOCUS_GAINED : SDL_WINDOWEVENT_FOCUS_LOST);
    }
    void close() override {  // the close button of the last window
        window_event(SDL_WINDOWEVENT_CLOSE);
        SDL_Event e = {};
        e.type = SDL_QUIT;
        re::sdl::WindowTestAccess::handle(window_, e);
    }

private:
    void key(Uint32 type, SDL_Keycode code, Uint16 mod, bool repeat) {
        SDL_Event e = {};
        e.type = type;
        e.key.keysym.sym = code;
        e.key.keysym.mod = mod;
        e.key.repeat = repeat ? 1 : 0;
        re::sdl::WindowTestAccess::handle(window_, e);
    }
    void window_event(SDL_WindowEventID kind) {
        SDL_Event e = {};
        e.type = SDL_WINDOWEVENT;
        e.window.event = Uint8(kind);
        re::sdl::WindowTestAccess::handle(window_, e);
    }

    re::sdl::Window& window_;
};

}  // namespace

RE_TEST(sdl_window_background) {
    Env env(true);
    re::sdl::Window w("anvil test", 640, 480);
    check(w.background(), "ANVIL_BACKGROUND=1: background mode");
    check(w.width() > 0 && w.height() > 0 && w.native_handle() != nullptr, "window and renderer exist");

    const std::vector<uint32_t> img = test_image(640, 480);
    w.present(img.data(), 640, 480);
    check(w.pump_messages(), "pump after present: window open");

    // Mouse: inside the window, far outside (clamped to the image), and the keys.
    int ww = 0, wh = 0;
    SDL_GetWindowSize(static_cast<SDL_Window*>(w.native_handle()), &ww, &wh);
    push_motion(ww / 2, wh / 2);
    w.pump_messages();
    int x = -1, y = -1;
    w.mouse_in(640, 480, x, y);
    check(w.mouse_seen() && close_to(x, 320, 2) && close_to(y, 240, 2),
          "mouse in the middle of the window is the middle of the image (" + std::to_string(x) + "," +
              std::to_string(y) + ")");
    push_motion(-5000, -5000);
    w.pump_messages();
    w.mouse_in(640, 480, x, y);
    check(x == 0 && y == 0, "mouse far above left clamps to 0,0");
    push_motion(100000, 100000);
    w.pump_messages();
    w.mouse_in(640, 480, x, y);
    check(x == 639 && y == 479, "mouse far below right clamps to the last pixel");

    push_key(SDL_KEYDOWN, SDLK_w);
    w.pump_messages();
    check(w.key_down('W') && !w.key_down('A'), "key down is held until released");
    push_key(SDL_KEYUP, SDLK_w);
    w.pump_messages();
    check(!w.key_down('W'), "key up releases the key");

    // Esc closes unless the game uses it as "back".
    w.set_escape_closes(false);
    push_key(SDL_KEYDOWN, SDLK_ESCAPE);
    check(w.pump_messages() && w.key_down(re::kVkEscape), "Esc with escape_closes off: window stays");
    w.set_escape_closes(true);
    push_key(SDL_KEYDOWN, SDLK_ESCAPE);
    check(!w.pump_messages(), "Esc with escape_closes on: pump_messages returns false");
}

RE_TEST(sdl_window_mouse_pixel_centre) {
    // 640x480 in 960x720, factor 1.5: a click lands on the image pixel that is drawn at the window pixel's centre.
    Env env(true);
    re::sdl::Window w("anvil test", 960, 720);
    check(w.width() == 960 && w.height() == 720, "dummy driver: one pixel per point");
    for (int i = 0; i < 3; ++i) {
        push_motion(149 + i, 149 + i);
        w.pump_messages();
        int x = -1, y = -1;
        w.mouse_in(640, 480, x, y);
        check(x == 99 + i && y == 99 + i,
              "window " + std::to_string(149 + i) + " is image " + std::to_string(x) + "," + std::to_string(y));
    }
}

RE_TEST(sdl_window_modes) {
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240);
    check(w.mode() == re::WindowMode::Windowed && !w.take_mode_changed(), "starts windowed");

    w.set_mode(re::WindowMode::Exclusive);
    check(w.mode() == re::WindowMode::Exclusive && w.planned_mode() == re::WindowMode::Exclusive,
          "background mode records the mode");
    check(w.exclusive_width() == 0 && w.exclusive_height() == 0, "no display mode switch");
    w.set_mode(re::WindowMode::Windowed);
    check(w.mode() == re::WindowMode::Windowed, "back to windowed");

    // Alt+Enter and Cmd+Enter toggle to the chosen full screen kind and back, without the game seeing Enter.
    push_key(SDL_KEYDOWN, SDLK_RETURN, KMOD_LALT);
    w.pump_messages();
    check(w.mode() == re::WindowMode::Borderless && w.take_mode_changed() && !w.take_mode_changed(),
          "Alt+Enter: borderless, change reported once");
    check(!w.key_down(re::kVkReturn), "Alt+Enter is not seen as Enter");
    push_key(SDL_KEYDOWN, SDLK_RETURN, KMOD_LGUI);
    w.pump_messages();
    check(w.mode() == re::WindowMode::Windowed && w.take_mode_changed(), "Cmd+Enter: back to windowed");
    w.set_fullscreen_kind(re::WindowMode::Exclusive);
    push_key(SDL_KEYDOWN, SDLK_RETURN, KMOD_LALT);
    w.pump_messages();
    check(w.mode() == re::WindowMode::Exclusive, "Alt+Enter picks the configured full screen kind");

    // The mouse is never captured in background mode.
    re::Rect r;
    w.set_mouse_confined(true);
    w.pump_messages();
    check(!w.clip_rect(r), "background mode: mouse stays free");
    check(re::sdl::Window::fitting_scale(640, 480, "ANVIL_BACKGROUND") >= 1, "fitting_scale is at least 1");
}

RE_TEST(sdl_window_tile) {
    Env env(true);
    const re::Rect tile = {10, 20, 410, 320};
    re::sdl::Window w("anvil tile", 640, 480, &tile);
    const re::Rect p = w.planned_rect();
    check(p.left == 10 && p.top == 20 && p.right == 410 && p.bottom == 320, "planned_rect is the tile");
    push_key(SDL_KEYDOWN, SDLK_RETURN, KMOD_LALT);
    w.pump_messages();
    check(w.mode() == re::WindowMode::Windowed && !w.take_mode_changed(), "tile: Alt+Enter has no effect");
}

RE_TEST(sdl_window_wheel) {
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240);
    check(w.take_wheel() == 0, "no wheel event: 0");
    send_wheel(w, 1);
    send_wheel(w, 2);
    check(w.take_wheel() == 3 * re::sdl::kWheelNotch, "three notches away from the user add up");
    check(w.take_wheel() == 0, "the wheel is reported once");
    send_wheel(w, -1);
    check(w.take_wheel() == -re::sdl::kWheelNotch, "towards the user is negative");
    send_wheel(w, -1, true);
    check(w.take_wheel() == re::sdl::kWheelNotch, "natural scrolling: the direction of the wheel itself counts");

#if SDL_VERSION_ATLEAST(2, 0, 18)
    // A trackpad sends tiny steps. 480 of 1/480 notch are one notch, although each is less than one unit.
    int sum = 0;
    for (int i = 0; i < 480; ++i) {
        send_wheel(w, 1.0f / 480);
        sum += w.take_wheel();
    }
    check(close_to(sum, re::sdl::kWheelNotch, 1), "small steps are not lost (" + std::to_string(sum) + ")");
#endif
}

RE_TEST(sdl_window_text) {
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240);
    // SDL2 switches text input on with the video system; macOS would show the accent popup over a game.
    check(SDL_IsTextInputActive() == SDL_FALSE, "SDL text input is off right after creation");
    send_text(w, "x");
    check(w.take_text().empty(), "text input off (default): nothing is collected");

    w.set_text_input(true);
    check(SDL_IsTextInputActive() == SDL_TRUE, "SDL text input is on");
    send_text(w, "a");
    send_text(w, "\xC3\xA4");  // a umlaut
    check(w.take_text() == "a\xC3\xA4", "typed characters arrive in order as UTF-8");
    check(w.take_text().empty(), "text is reported once");

    // Nobody reads: the buffer stays bounded and never ends in half a character.
    for (int i = 0; i < 300; ++i) {
        send_text(w, "\xE2\x82\xAC");  // euro sign, 3 bytes
    }
    const std::string full = w.take_text();
    check(!full.empty() && full.size() <= 256 && full.size() % 3 == 0,
          "unread text is bounded (" + std::to_string(full.size()) + " bytes)");

    send_text(w, "old");
    w.set_text_input(true);
    check(w.take_text() == "old", "switching on twice keeps the text");
    send_text(w, "old");
    w.set_text_input(false);
    check(SDL_IsTextInputActive() == SDL_FALSE, "SDL text input is off");
    w.set_text_input(true);
    check(w.take_text().empty(), "switching off drops unread text");
}

RE_TEST(sdl_window_plus_minus) {
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240);
    push_key(SDL_KEYDOWN, SDLK_EQUALS);  // US layout, the + key
    push_key(SDL_KEYDOWN, SDLK_PLUS);    // German layout
    push_key(SDL_KEYDOWN, SDLK_KP_PLUS);
    w.pump_messages();
    check(w.key_down(re::kVkOemPlus) && w.key_down(re::kVkAdd), "both + keys are held");
    check(w.take_plus_minus() == 3, "+ of the main keyboard (US, German) and of the number pad count up");
    check(w.take_plus_minus() == 0, "presses are reported once");
    push_key(SDL_KEYDOWN, SDLK_MINUS);
    push_key(SDL_KEYDOWN, SDLK_KP_MINUS);
    push_key(SDL_KEYUP, SDLK_MINUS);
    push_key(SDL_KEYDOWN, SDLK_w);
    w.pump_messages();
    check(w.take_plus_minus() == -2, "both - keys count down, releases and other keys do not count");

    SDL_Event e = {};
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_EQUALS;
    e.key.repeat = 1;
    SDL_PushEvent(&e);
    w.pump_messages();
    check(w.take_plus_minus() == 0, "key repeat does not count");
}

RE_TEST(sdl_window_resized) {
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240);
    w.pump_messages();
    check(!w.take_resized(), "a new window was not resized");
    SDL_SetWindowSize(static_cast<SDL_Window*>(w.native_handle()), 500, 300);
    w.pump_messages();
    check(w.width() == 500 && w.height() == 300, "width and height follow the window");
    check(w.take_resized() && !w.take_resized(), "the new size is reported once");
    SDL_SetWindowSize(static_cast<SDL_Window*>(w.native_handle()), 500, 300);
    w.pump_messages();
    check(!w.take_resized(), "the same size is no change");
}

RE_TEST(sdl_window_present_dummy) {
    // Not in background mode: the whole drawing path runs on the dummy driver with the software renderer.
    Env env(false);
    re::sdl::Window w("anvil test", 400, 240);
    check(!w.background(), "not background");
    w.set_presentation(true, true);
    std::vector<uint32_t> img = test_image(160, 120);
    w.present(img.data(), 160, 120);  // a different size than the window: borders with the blurred backdrop
    check(w.pump_messages(), "window open after present");
    img = test_image(200, 100);
    w.present(img.data(), 200, 100);  // new size: texture is recreated
    w.set_presentation(false, false);
    w.present(img.data(), 200, 100);  // fitted, black borders
    check(w.pump_messages(), "window open after presenting three images");

    // Change the scale on the live window. The left edge of the source moves to the physical pixel at x = 100.
    w.set_presentation(false, false, 1);
    w.present(img.data(), 200, 100);

    // Read back the frame: the image sits in the middle, the left half red and the right half blue.
    SDL_Renderer* ren = SDL_GetRenderer(static_cast<SDL_Window*>(w.native_handle()));
    int ow = 0, oh = 0;
    if (ren && SDL_GetRendererOutputSize(ren, &ow, &oh) == 0 && ow > 0 && oh > 0) {
        std::vector<uint32_t> px(size_t(ow) * oh);
        if (SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), ow * 4) == 0) {
            const uint32_t left = px[size_t(oh / 2) * ow + ow / 2 - ow / 8] & 0xffffff;
            const uint32_t right = px[size_t(oh / 2) * ow + ow / 2 + ow / 8] & 0xffffff;
            check(left == 0xc80000u && right == 0x0000c8u, "frame read back: left red, right blue");
            const auto middle = px.begin() + size_t(oh / 2) * ow;
            check((middle[ow / 2 - 101] & 0xFFFFFFu) == 0 && (middle[ow / 2 - 100] & 0xFFFFFFu) == 0xC80000u,
                  "live 1x starts exactly 100 physical pixels left of centre");
        }
    }
}

RE_TEST(sdl_window_client_size) {
    const char* file = "sdl-client-size.ini";
    check(re::remove_file(file), "start with no SDL placement");
    re::WindowOptions options;
    options.placement_file = file;
    {
        Env env(true);
        re::sdl::Window w("anvil test", 320, 240, options);
        w.set_client_size(500, 300);
        w.pump_messages();
        check(w.width() == 500 && w.height() == 300 && w.take_resized(), "the client area has the size asked for");
        w.set_client_size(0, 300);
        check(w.width() == 500, "an empty size is ignored");
        w.set_mode(re::WindowMode::Borderless);
        w.set_client_size(200, 100);
        check(w.width() == 500, "no effect in full screen");
        check(!w.minimized(), "never minimized in background mode");
        w.set_title("other title");
        check(std::string(SDL_GetWindowTitle(static_cast<SDL_Window*>(w.native_handle()))) == "other title",
              "new title");

        const re::Rect tile = {10, 20, 410, 320};
        re::sdl::Window t("anvil tile", 640, 480, &tile);
        t.set_client_size(200, 100);
        check(t.width() == 400 && t.height() == 300, "a tile keeps its size");
    }
    check(!re::WindowPlacementFile(file, true).saved(), "background SDL run saves nothing");

    Env env(false);  // the dummy video driver still keeps this off the desktop
    {
        re::sdl::Window w("anvil test", 320, 240, options);
        w.set_client_size(500, 300);
        w.set_mode(re::WindowMode::Borderless);
    }
    {
        re::sdl::Window w("anvil test", 320, 240, options);
        check(w.width() == 500 && w.height() == 300, "SDL restarts at the last windowed size after fullscreen");
    }
    options.explicit_size = true;
    {
        re::sdl::Window w("anvil test", 320, 240, options);
        check(w.width() == 320 && w.height() == 240, "SDL opens at the explicit startup size");
    }
    check(re::remove_file(file), "remove the SDL placement fixture");
}

RE_TEST(sdl_window_event_hook) {
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240);
    std::string seen;
    w.set_event_hook([&](const void* event) {
        const SDL_Event& e = *static_cast<const SDL_Event*>(event);
        if (e.type != SDL_KEYDOWN && e.type != SDL_KEYUP) return false;
        seen += e.type == SDL_KEYDOWN ? '+' : '-';
        seen += char(e.key.keysym.sym);
        return e.key.keysym.sym == SDLK_b;
    });
    push_key(SDL_KEYDOWN, SDLK_a);
    push_key(SDL_KEYDOWN, SDLK_b);
    push_key(SDL_KEYDOWN, SDLK_c);
    push_key(SDL_KEYUP, SDLK_c);
    w.pump_messages();
    check(seen == "+a+b+c-c", "the hook sees every key in order (" + seen + ")");
    check(w.key_down('A') && !w.key_down('B') && !w.key_down('C'), "true hides the event from the window");
    w.set_event_hook(nullptr);
    push_key(SDL_KEYDOWN, SDLK_b);
    w.pump_messages();
    check(w.key_down('B'), "without a hook the window gets everything");
}

RE_TEST(sdl_window_case_keys_and_text) {
    Env env(true);
    re::window_cases::keys_and_text<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_control_codes) {
    Env env(true);
    re::window_cases::control_codes<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_modifiers) {
    Env env(true);
    re::window_cases::modifiers<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_mouse) {
    Env env(true);
    re::window_cases::mouse<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_relative_motion) {
    Env env(true);
    re::window_cases::relative_motion<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_focus_lost) {
    Env env(true);
    re::window_cases::focus_lost<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_events_off) {
    Env env(true);
    re::window_cases::events_off<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_alt_enter) {
    Env env(true);
    re::window_cases::alt_enter<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_close_query) {
    Env env(true);
    re::window_cases::close_query<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_case_display_modes) {
    Env env(true);
    re::window_cases::display_modes<re::sdl::Window, SdlFeeder>();
}

RE_TEST(sdl_window_options) {
    // visible = false: a normal window that nobody sees. It draws, but it never changes the screen or holds the mouse.
    Env env(false);
    re::WindowOptions options;
    options.visible = false;
    options.background_env = nullptr;
    re::sdl::Window w("anvil test", 320, 240, options);
    auto* handle = static_cast<SDL_Window*>(w.native_handle());
    check(!w.background() && (SDL_GetWindowFlags(handle) & SDL_WINDOW_HIDDEN) != 0, "hidden, not in background mode");
    const std::vector<uint32_t> img = test_image(320, 240);
    w.present(img.data(), 320, 240);
    w.set_mode(re::WindowMode::Borderless);
    w.set_mouse_confined(true);
    w.pump_messages();
    re::Rect clip;
    check(w.mode() == re::WindowMode::Borderless && !w.clip_rect(clip), "the mode is recorded, the mouse stays free");
    check((SDL_GetWindowFlags(handle) & SDL_WINDOW_HIDDEN) != 0 && w.width() == 320, "still hidden and as large");

    const re::Rect tile = {10, 20, 410, 320};
    options.tile = &tile;
    options.alt_enter_switches = false;
    re::sdl::Window t("anvil tile", 640, 480, options);
    SdlFeeder(t).alt_enter();
    check(t.width() == 400 && t.height() == 300 && !t.take_alt_enter(), "a tile has its size and ignores Alt+Enter");
    check(!re::sdl::Window::display_modes(handle).empty(), "modes of the monitor a window is on");
}

RE_TEST(sdl_window_minimized_event) {
    // Minimizing takes the focus as well: one FocusLost for both, in any order.
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240, re::window_cases::with_events());
    w.take_events();
    for (const auto kind : {SDL_WINDOWEVENT_MINIMIZED, SDL_WINDOWEVENT_FOCUS_LOST, SDL_WINDOWEVENT_FOCUS_GAINED,
                            SDL_WINDOWEVENT_FOCUS_LOST, SDL_WINDOWEVENT_MINIMIZED}) {
        SDL_Event e = {};
        e.type = SDL_WINDOWEVENT;
        e.window.event = Uint8(kind);
        re::sdl::WindowTestAccess::handle(w, e);
    }
    re::window_cases::check_events(w, "blur, focus, blur", "one FocusLost each time");
}

RE_TEST(sdl_window_event_wheel_parts) {
#if SDL_VERSION_ATLEAST(2, 0, 18)
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240, re::window_cases::with_events());
    w.take_events();
    for (int i = 0; i < 480; ++i) send_wheel(w, 1.0f / 480);
    int sum = 0;
    for (const re::WindowEvent& e : w.take_events()) {
        check(e.type == re::WindowEvent::Type::Wheel && e.value != 0, "no empty wheel event");
        sum += e.value;
    }
    check(close_to(sum, re::kWheelNotch, 1), "small steps are not lost (" + std::to_string(sum) + ")");
#endif
}

RE_TEST(sdl_window_escape_asks) {
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240);
    w.set_close_query([] { return false; });
    SdlFeeder(w).key_down(re::kVkEscape);
    check(w.pump_messages(), "Esc is a close request like the others");
}

RE_TEST(sdl_window_relative_mouse) {
    // Confined, pointer hidden and mouse_delta() in use: the pointer is held until the mouse is free again.
    Env env(false);
    re::sdl::Window w("anvil test", 320, 240);
    SdlFeeder feed(w);
    w.pump_messages();
    feed.focus(true);
    feed.button(re::kVkLButton, true, 5, 5);  // a window catches the mouse after a click
    w.set_cursor_hidden(true);
    w.set_mouse_confined(true);
    w.pump_messages();
    check(SDL_GetRelativeMouseMode() == SDL_FALSE, "a game with its own pointer keeps the position");
    int dx = 0, dy = 0;
    w.mouse_delta(dx, dy);
    w.pump_messages();
    check(SDL_GetRelativeMouseMode() == SDL_TRUE, "looking around: the pointer is held");
    w.set_mouse_confined(false);
    check(SDL_GetRelativeMouseMode() == SDL_FALSE, "not confined any more: the pointer is free");
}

RE_TEST(sdl_window_wait) {
    Env env(true);
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    re::sdl::Window::wait(0);
    re::sdl::Window::wait(-5);
    re::sdl::Window::wait(20);  // without video: only sleeps
    check(Clock::now() - start >= std::chrono::milliseconds(15), "sleeps without a window");
    re::sdl::Window w("anvil test", 320, 240);
    w.pump_messages();
    push_key(SDL_KEYDOWN, SDLK_w);
    const auto before = Clock::now();
    re::sdl::Window::wait(5000);
    check(Clock::now() - before < std::chrono::milliseconds(2500), "an event ends the wait");
    w.pump_messages();
    check(w.key_down('W'), "the event is still there");
}

RE_TEST(sdl_window_gl_errors) {
    Env env(true);
    // The dummy driver has no OpenGL: a clear error, and SDL is left clean.
    std::string error;
    try {
        re::sdl::Window w("anvil test", 320, 240, re::sdl::GlConfig{});
    } catch (const std::runtime_error& e) {
        error = e.what();
    }
    check(error.find("Could not create the") == 0, "no OpenGL: runtime_error (" + error + ")");
    check(SDL_WasInit(SDL_INIT_VIDEO) == 0, "the failed window released the video system");

    re::sdl::Window w("anvil test", 320, 240);
    check(w.gl_context() == nullptr, "image window: no OpenGL context");
    int refused = 0;
    try {
        w.swap();
    } catch (const std::logic_error&) {
        ++refused;
    }
    try {
        w.make_current();
    } catch (const std::logic_error&) {
        ++refused;
    }
    try {
        w.set_vsync(true);
    } catch (const std::logic_error&) {
        ++refused;
    }
    check(refused == 3, "image window: the OpenGL calls are refused");
}

RE_TEST(sdl_window_gl) {
    Env env(true);
    const std::unique_ptr<re::sdl::Window> w = gl_window({});
    if (!w) return;
    check(w->background() && w->gl_context() != nullptr, "context exists in background mode");
    check((SDL_GetWindowFlags(static_cast<SDL_Window*>(w->native_handle())) & SDL_WINDOW_HIDDEN) != 0,
          "the window is hidden");
    const Gl gl;
    GLint major = 0, minor = 0, profile = 0;
    gl.get_integer(GL_MAJOR_VERSION, &major);
    gl.get_integer(GL_MINOR_VERSION, &minor);
    gl.get_integer(GL_CONTEXT_PROFILE_MASK, &profile);
    check(major * 10 + minor >= 33 && (profile & GL_CONTEXT_CORE_PROFILE_BIT) != 0,
          "OpenGL " + std::to_string(major) + "." + std::to_string(minor) + " core");

    // What a game does in the background: draw into its own framebuffer and read it.
    GLuint fbo = 0, color = 0;
    gl.gen_framebuffers(1, &fbo);
    gl.gen_renderbuffers(1, &color);
    gl.bind_renderbuffer(GL_RENDERBUFFER, color);
    gl.renderbuffer_storage(GL_RENDERBUFFER, GL_RGBA8, 16, 16);
    gl.bind_framebuffer(GL_FRAMEBUFFER, fbo);
    gl.framebuffer_renderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    check(gl.check_framebuffer(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "framebuffer complete");
    check(gl.clear_and_read(8, 8) == 0x3366ccu, "drawn and read back");
    w->swap();
    check(gl.get_error() == GL_NO_ERROR, "no OpenGL error");

    check(w->set_vsync(true) && SDL_GL_GetSwapInterval() == 0, "background mode never waits for the screen");

    // Input, sizes and modes as in the image window.
    w->pump_messages();
    w->take_resized();
    w->set_client_size(800, 600);
    w->pump_messages();
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(static_cast<SDL_Window*>(w->native_handle()), &dw, &dh);
    check(close_to(w->width(), 800, 1) && close_to(w->height(), 600, 1) && w->take_resized(),
          "client size in real pixels");
    check(dw == w->width() && dh == w->height(), "width and height are the size to draw");
    int ww = 0, wh = 0, x = 0, y = 0;
    SDL_GetWindowSize(static_cast<SDL_Window*>(w->native_handle()), &ww, &wh);
    push_motion(ww / 2, wh / 2);
    push_key(SDL_KEYDOWN, SDLK_w);
    push_key(SDL_KEYDOWN, SDLK_RETURN, KMOD_LALT);
    w->pump_messages();
    w->mouse_in(640, 480, x, y);
    check(close_to(x, 320, 2) && close_to(y, 240, 2), "mouse in the middle of the window is the middle of the image");
    check(w->key_down('W') && w->mode() == re::WindowMode::Borderless && w->take_mode_changed(),
          "keys and Alt+Enter work");

    bool refused = false;
    const uint32_t pixel = 0;
    try {
        w->present(&pixel, 1, 1);
    } catch (const std::logic_error&) {
        refused = true;
    }
    check(refused, "present is refused in a window with OpenGL");

    // A second window takes the context, make_current brings it back.
    {
        const std::unique_ptr<re::sdl::Window> other = gl_window({});
        check(other && SDL_GL_GetCurrentContext() == other->gl_context(), "a new window has the current context");
        w->make_current();
        check(SDL_GL_GetCurrentContext() == w->gl_context(), "make_current brings the context back");
    }
    check(gl.clear_and_read(8, 8) == 0x3366ccu, "the first context survives the second window");
}

RE_TEST(sdl_window_gl_legacy) {
    // The fixed function pipeline of old engines: 2.1 without a profile. background without the environment variable.
    Env env(false);
    re::sdl::GlConfig config;
    config.major = 2;
    config.minor = 1;
    config.core = false;
    config.background = true;
    const std::unique_ptr<re::sdl::Window> w = gl_window(config);
    if (!w) return;
    check(w->background(), "GlConfig::background: hidden without the environment variable");
    GLint depth = 0;
    const Gl gl;
    gl.get_integer(GL_DEPTH_BITS, &depth);  // removed in core profiles
    check(depth >= 24 && gl.get_error() == GL_NO_ERROR, "old OpenGL state is there, depth " + std::to_string(depth));
}

RE_TEST(sdl_window_gl_shown) {
    if (!gl_required()) {
        std::printf("ANVIL_TEST_GL is not set: no window is shown\n");
        return;
    }
    Env env(false);
    re::sdl::GlConfig config;
    config.vsync = false;
    const std::unique_ptr<re::sdl::Window> w = gl_window(config);
    if (!w) return;
    const Gl gl;
    check(!w->background() && !w->minimized(), "the window is shown");
    w->set_client_size(400, 300);
    for (int i = 0; i < 10; ++i) {
        w->pump_messages();
        gl.viewport(0, 0, w->width(), w->height());
        check(gl.clear_and_read(w->width() / 2, w->height() / 2) == 0x3366ccu, "frame drawn into the window");
        w->swap();
    }
    check(close_to(w->width(), 400, 1) && close_to(w->height(), 300, 1), "client size in real pixels");
    check(gl.get_error() == GL_NO_ERROR, "no OpenGL error");
    w->set_mode(re::WindowMode::Borderless);
    for (int i = 0; i < 250 && w->width() <= 400; ++i) {
        w->pump_messages();
        w->swap();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    check(w->width() > 400 && w->height() > 300 && w->take_resized(),
          "full screen: " + std::to_string(w->width()) + "x" + std::to_string(w->height()));
    w->set_mode(re::WindowMode::Windowed);
    for (int i = 0; i < 250 && w->width() != 400; ++i) {
        w->pump_messages();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    check(close_to(w->width(), 400, 1) && close_to(w->height(), 300, 1), "back to the window size");
}

RE_TEST(sdl_audio_silent) {
    // Background mode: no device, a thread renders at the pace of the clock into a scratch buffer.
    Env env(true);
    std::atomic<uint64_t> frames{0};
    std::atomic<int> calls{0};
    {
        re::sdl::AudioOutput out(44100, [&](int16_t* samples, size_t n) {
            frames += n;
            ++calls;
            for (size_t i = 0; i < n * 2; ++i) samples[i] = 0;  // the scratch buffer is writable for n frames
        });
        check(!out.has_output(), "background mode: no output");
        check(out.latency_seconds() == 0.0, "no output: no latency");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const uint64_t n = frames;
        check(n > 1000 && n < 44100 / 2, "100 ms of silence: several frames rendered (" + std::to_string(n) + ")");
        check(calls > 1, "the callback runs repeatedly");
    }
    const uint64_t after = frames;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    check(frames == after, "destructor stops the thread");
}

RE_TEST(sdl_audio_silent_parameter) {
    // silent = true: no device although background mode is off and the dummy driver would open one.
    Env env(false);
    std::atomic<uint64_t> frames{0};
    re::sdl::AudioOutput out(44100, [&](int16_t*, size_t n) { frames += n; }, "ANVIL_BACKGROUND", true);
    check(!out.has_output() && out.latency_seconds() == 0.0, "silent: no output");
    for (int i = 0; i < 50 && frames == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    check(frames > 0 && out.frames_written() == 0, "silent: the callback runs, no device pulls frames");
}

RE_TEST(sdl_audio_paced_pull) {
    Env env(false);
    re::audio_cases::check_paced_pull<re::sdl::AudioOutput>();
}

RE_TEST(sdl_audio_options) {
    // Silence::Never opens a device in background mode too, the default does not.
    Env env(true);
    re::AudioOutputOptions options;
    const re::sdl::AudioOutput background(44100, [](int16_t*, size_t) {}, options);
    check(!background.has_output(), "background mode: no output");
    options.silence = re::Silence::Never;
    const re::sdl::AudioOutput never_silent(
        44100, [](int16_t* s, size_t n) { std::fill(s, s + n * 2, int16_t(0)); }, options);
    check(never_silent.has_output() && never_silent.underruns() == 0, "never silent: the dummy driver plays");
}

RE_TEST(sdl_audio_exception) {
    // An exception in the callback never escapes: the silent thread survives and keeps asking.
    Env env(true);
    std::atomic<int> calls{0};
    {
        re::sdl::AudioOutput out(44100, [&](int16_t*, size_t) {
            ++calls;
            throw 1;
        });
        // Usually 20 ms; a busy CI machine needs longer.
        for (int i = 0; i < 100 && calls < 2; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    check(calls > 1, "throwing callback is called again (" + std::to_string(calls) + ")");
}

RE_TEST(sdl_audio_dummy_device) {
    // Not in background mode: the dummy audio driver opens a device that pulls frames.
    Env env(false);
    std::atomic<uint64_t> frames{0};
    re::sdl::AudioOutput out(44100, [&](int16_t* samples, size_t n) {
        frames += n;
        for (size_t i = 0; i < n * 2; ++i) samples[i] = 0;
    });
    check(out.has_output(), "dummy driver: output exists");
    check(out.latency_seconds() > 0.0 && out.latency_seconds() < 1.0, "latency is one device buffer");
    for (int i = 0; i < 50 && out.frames_written() == 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    check(out.frames_written() > 0 && frames > 0, "the device pulled frames from the callback");
}

// The performance display lies on the shown image; the software renderer of the dummy driver keeps it readable.
RE_TEST(sdl_window_overlay) {
    Env env(false);
    re::sdl::Window w("overlay", 640, 480);
    re::perf::Display perf;
    perf.set_level(re::perf::Level::Small);
    perf.set_corner(re::perf::Corner::TopLeft);
    w.set_overlay(&perf);
    const std::vector<std::uint32_t> white(640 * 480, 0xFFFFFFFFu);
    w.present(white.data(), 640, 480);
    SDL_Renderer* renderer = SDL_GetRenderer(static_cast<SDL_Window*>(w.native_handle()));
    const auto red_at = [&](int x, int y) {
        std::uint32_t pixel = 0;
        const SDL_Rect at = {x, y, 1, 1};
        SDL_RenderReadPixels(renderer, &at, SDL_PIXELFORMAT_ARGB8888, &pixel, 4);
        return (pixel >> 16) & 0xFF;
    };
    check(red_at(4, 4) > 0x40 && red_at(4, 4) < 0x80, "the panel darkens the image: " + std::to_string(red_at(4, 4)));
    check(red_at(600, 400) == 0xFF, "the rest of the image stays");
    w.set_overlay(nullptr);
    w.present(white.data(), 640, 480);
    check(red_at(4, 4) == 0xFF, "no display, no panel");
}

RE_TEST(sdl_window_size_choice) {
    Env env(false);
    const char* file = "sdl-window-size-choice.ini";
    re::WindowOptions options;
    options.placement_file = file;
    options.window_size = {640, 480};
    {
        re::sdl::Window w("anvil size test", 420, 300, options);
        check(w.width() == 640 && w.height() == 480, "startup applies the explicit client pixel size");
        w.set_mode(re::WindowMode::Borderless);
        check(w.set_window_size({720, 480}), "fullscreen accepts a deferred choice");
        w.set_mode(re::WindowMode::Windowed);
        w.pump_messages();
        check(w.width() == 720 && w.height() == 480, "return to windowed applies the new choice");
        check(!w.set_window_size({16000, 16000}), "reject a size larger than the display");
        check(w.width() == 720 && w.height() == 480, "keep the previous dimensions after rejection");
    }
    options.window_size = {};
    {
        re::sdl::Window w("anvil size test", 420, 300, options);
        check(w.width() == 420 && w.height() == 300, "explicit runs only remember the position");
        check(w.set_window_size({640, 480}), "apply another explicit size");
        auto* native = static_cast<SDL_Window*>(w.native_handle());
        SDL_SetWindowSize(native, 500, 300);
        SDL_Event sized = {};
        sized.type = SDL_WINDOWEVENT;
        sized.window.windowID = SDL_GetWindowID(native);
        sized.window.event = SDL_WINDOWEVENT_RESIZED;
        SDL_PushEvent(&sized);
        w.pump_messages();
        check(w.take_window_size_reset(), "an external resize resets the fixed choice");
    }
    {
        re::sdl::Window w("anvil size test", 420, 300, options);
        check(w.width() == 500 && w.height() == 300, "Automatic remembers the manually resized window");
    }
    check(re::remove_file(file), "remove the window size fixture");
}
