// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// SDL window and audio output with the SDL dummy drivers: no screen and no sound card needed. The test forces the dummy
// drivers itself, so running it on a desktop never opens a window or plays a sound.
#include <SDL.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "re/sdl/audio_output.h"
#include "re/sdl/window.h"
#include "re/test.h"
#include "re/vk.h"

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

bool near(int a, int b, int tolerance) {
    return a >= b - tolerance && a <= b + tolerance;
}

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
    check(w.mouse_seen() && near(x, 320, 2) && near(y, 240, 2),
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
    check(near(sum, re::sdl::kWheelNotch, 1), "small steps are not lost (" + std::to_string(sum) + ")");
#endif
}

RE_TEST(sdl_window_text) {
    Env env(true);
    re::sdl::Window w("anvil test", 320, 240);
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

    // Read back the frame: the image sits in the middle, the left half red and the right half blue.
    SDL_Renderer* ren = SDL_GetRenderer(static_cast<SDL_Window*>(w.native_handle()));
    int ow = 0, oh = 0;
    if (ren && SDL_GetRendererOutputSize(ren, &ow, &oh) == 0 && ow > 0 && oh > 0) {
        std::vector<uint32_t> px(size_t(ow) * oh);
        if (SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), ow * 4) == 0) {
            const uint32_t left = px[size_t(oh / 2) * ow + ow / 2 - ow / 8] & 0xffffff;
            const uint32_t right = px[size_t(oh / 2) * ow + ow / 2 + ow / 8] & 0xffffff;
            check(left == 0xc80000u && right == 0x0000c8u, "frame read back: left red, right blue");
        }
    }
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

RE_TEST(sdl_audio_exception) {
    // An exception in the callback never escapes: the silent thread survives and keeps asking.
    Env env(true);
    std::atomic<int> calls{0};
    {
        re::sdl::AudioOutput out(44100, [&](int16_t*, size_t) {
            ++calls;
            throw 1;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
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
