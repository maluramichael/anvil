// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Main window on SDL2 with a message pump, key and mouse state, and presentation of an ARGB image. Nothing in here
// knows a game: the game hands over finished pixels.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "re/vk.h"

namespace re {

// Window, borderless (desktop-sized) or full screen. SDL has no exclusive mode switch of the display, so Exclusive is
// borderless at desktop size; the value is kept so a game can store and offer the same three choices on every platform.
enum class WindowMode { Windowed, Borderless, Exclusive };

}  // namespace re

namespace re::sdl {

// One notch of the mouse wheel in take_wheel() (the value of WHEEL_DELTA on Windows).
constexpr int kWheelNotch = 120;

// Error message for the user (stderr plus an SDL message box). Only for runs with someone watching.
void show_error_box(const char* title, const char* text);

// Main window with message pump, key and mouse state. Shows an ARGB image: centered, the aspect ratio stays, enlarged
// by whole factors on request (re/viewport.h), borders filled black or blurred. Alt+Enter (Option+Enter, Cmd+Enter)
// switches between window and full screen. All sizes are real pixels: on high-DPI screens the window is half as large
// in points, so "enlarge by whole factors" stays whole.
//
// Background mode (environment variable named by background_env, any value except empty and "0"; for automatic test
// runs while somebody works on the machine): hidden window, no drawing, no focus; mode changes are only recorded
// (mode(), planned_mode()) and never applied, and the mouse is never captured.
class Window {
public:
    // tile: the window gets exactly this rectangle (outer size in real pixels) and is never switched to full screen or
    // captured, for showing several windows at once. Alt+Enter has no effect then and the mouse is never captured.
    Window(const std::string& title, int client_w, int client_h, const re::Rect* tile = nullptr,
           const char* background_env = "ANVIL_BACKGROUND");
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Handles all pending events. false as soon as the window was closed.
    bool pump_messages();
    // Shows an image of w x h pixels, format 0xAARRGGBB (alpha is ignored), rows w * 4 bytes apart.
    void present(const uint32_t* argb_pixels, int w, int h);

    // true in background mode: nothing is drawn, nothing is grabbed.
    bool background() const { return background_; }

    // ---- Display ----
    // Largest whole factor with which a window for src_w x src_h including its frame fits the usable desktop area
    // (at least 1). Initializes video for the call; background_env as in the constructor.
    static int fitting_scale(int src_w, int src_h, const char* background_env = "ANVIL_BACKGROUND");
    void set_mode(WindowMode m);
    // Size of the image present will show (before the first present; afterwards the last one shown counts).
    void set_content_size(int w, int h) { src_w_ = w, src_h_ = h; }
    WindowMode mode() const { return mode_; }
    // Which full screen Alt+Enter picks from the window (borderless or exclusive).
    void set_fullscreen_kind(WindowMode m) {
        fullscreen_kind_ = m == WindowMode::Exclusive ? m : WindowMode::Borderless;
    }
    // true if Alt+Enter switched the mode since the last call (to store the setting).
    bool take_mode_changed();
    // integer: enlarge by whole factors (otherwise fit); blur_borders: blurred borders (otherwise black).
    void set_presentation(bool integer, bool blur_borders) { integer_ = integer, blur_ = blur_borders; }

    // ---- Mouse ----
    // Keep the mouse in the window while want holds, the window is in front and (in window mode) it was clicked once
    // since activation. Call every frame; losing focus and minimizing release the mouse at once.
    void set_mouse_confined(bool want);
    // Hide the system pointer when the game draws its own.
    void set_cursor_hidden(bool hidden) { cursor_hidden_ = hidden; }

    // Wheel movement since the last call, kWheelNotch per notch, positive away from the user. Finer wheels and
    // trackpads give parts of a notch. The direction is that of the wheel itself, also with "natural scrolling" on
    // macOS.
    int take_wheel();

    // ---- Keyboard events ----
    // Typed characters, for name fields and chat. Off by default; switching off drops what was not read.
    void set_text_input(bool on);
    // Characters typed since the last call as UTF-8, without control characters (Backspace and Enter are keys). At most
    // 256 bytes are kept until the call.
    std::string take_text();
    // Presses of + minus presses of - since the last call, main keyboard and number pad, without key repeat. Counts
    // presses that were too short for key_down (zoom, volume).
    int take_plus_minus();

    // ---- Inspection (tests, background mode) ----
    // In background mode, mode changes are only recorded, never applied; outside it they show the applied state.
    re::Rect planned_rect() const { return planned_rect_; }
    WindowMode planned_mode() const { return mode_; }
    int exclusive_width() const { return exclusive_w_; }  // always 0: no display mode switch, Exclusive is borderless
    int exclusive_height() const { return exclusive_h_; }
    bool clip_rect(re::Rect& r) const;  // false: mouse free

    // The SDL_Window*.
    void* native_handle() const { return window_; }
    int width() const { return width_; }
    int height() const { return height_; }
    // true if width() or height() changed since the last call, whatever the reason (user, mode change, other screen).
    bool take_resized();
    bool key_down(int virtual_key) const { return keys_[virtual_key & 0xff]; }
    // Mouse position in window pixels.
    int mouse_x() const { return mouse_x_; }
    int mouse_y() const { return mouse_y_; }
    // Mouse position in the shown image of size src_w x src_h (clamped to the image).
    void mouse_in(int src_w, int src_h, int& x, int& y) const;
    bool mouse_left() const { return mouse_left_; }
    bool mouse_right() const { return mouse_right_; }
    // true as soon as the mouse moved over the window once (before that the position is unknown).
    bool mouse_seen() const { return mouse_seen_; }
    // Esc closes the window (default). A game menu needs Esc as the "back" key.
    void set_escape_closes(bool on) { escape_closes_ = on; }

private:
    friend struct WindowTestAccess;            // tests/test_sdl_window.cpp hands events in directly
    void handle_event(const void* sdl_event);  // SDL_Event
    void update_size();                        // width_, height_ in real pixels
    void release_mouse();
    void update_clip();

    void* window_ = nullptr;    // SDL_Window*
    void* renderer_ = nullptr;  // SDL_Renderer*
    void* texture_ = nullptr;   // SDL_Texture*, memory of the shown image
    void* backdrop_tex_ = nullptr;
    int texture_w_ = 0, texture_h_ = 0;
    int backdrop_w_ = 0, backdrop_h_ = 0;
    int width_ = 0;
    int height_ = 0;
    bool background_ = false;
    bool closed_ = false;
    bool keys_[256] = {};
    int mouse_x_ = 0;
    int mouse_y_ = 0;
    bool mouse_left_ = false;
    bool mouse_right_ = false;
    bool mouse_seen_ = false;
    bool escape_closes_ = true;
    float wheel_ = 0;  // in kWheelNotch units, the part below one unit stays for the next call
    int plus_minus_ = 0;
    bool text_input_ = false;
    std::string text_;
    bool resized_ = false;
    bool tiled_ = false;

    WindowMode mode_ = WindowMode::Windowed;
    WindowMode fullscreen_kind_ = WindowMode::Borderless;
    bool mode_changed_ = false;
    bool integer_ = true;
    bool blur_ = true;
    int src_w_ = 0, src_h_ = 0;  // last shown image
    std::vector<uint32_t> backdrop_;

    bool cursor_hidden_ = false;
    bool active_ = false;
    re::Rect planned_rect_ = {};
    int exclusive_w_ = 0, exclusive_h_ = 0;
    re::Rect clip_rect_ = {};
    bool clip_valid_ = false;
    bool want_clip_ = false;
    bool armed_ = false;  // window mode: after a click into the image
    bool clipped_ = false;
};

}  // namespace re::sdl
