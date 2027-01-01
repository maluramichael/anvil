// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Main window on SDL2 with a message pump, key and mouse state, and presentation of an ARGB image or an OpenGL context
// the game draws with. Nothing in here knows a game: the game hands over finished pixels or draws itself.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "re/vk.h"
#include "re/window_placement.h"
#include "re/window_types.h"

struct SDL_Window;

namespace re::perf {
class Display;
}

namespace re::sdl {

using re::GlConfig;
using re::kWheelNotch;

// Error message for the user (stderr plus an SDL message box). Only for runs with someone watching.
void show_error_box(const char* title, const char* text);

// Main window with message pump, key and mouse state. Shows an ARGB image: centered, the aspect ratio stays, enlarged
// by whole factors on request (re/viewport.h), borders filled black or blurred. Alt+Enter (Option+Enter, Cmd+Enter)
// switches between window and full screen. All sizes are real pixels: on high-DPI screens the window is half as large
// in points, so "enlarge by whole factors" stays whole. Only the constructors take the client size in points, because
// the screen of the window is not known before; set_client_size() takes real pixels.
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
    // Window with an OpenGL context instead of image output: the game draws with OpenGL and calls swap(); everything
    // else (input, modes, tile, background mode) is the same. The context is current when the constructor returns and
    // lives as long as the window. It also exists in background mode: draw into a framebuffer object then, the hidden
    // window itself has no reliable content. Throws std::runtime_error when the system has no such context.
    Window(const std::string& title, int client_w, int client_h, const GlConfig& gl, const re::Rect* tile = nullptr,
           const char* background_env = "ANVIL_BACKGROUND");
    // The same two windows with all options (re/window_types.h).
    Window(const std::string& title, int client_w, int client_h, const WindowOptions& options);
    Window(const std::string& title, int client_w, int client_h, const GlConfig& gl, const WindowOptions& options);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Handles all pending events. false as soon as the window was closed.
    bool pump_messages();
    // Sees every event before the window does, in order. event is the SDL_Event* (mouse positions in points, not
    // pixels). true: the window ignores the event, for example to handle Alt+Enter in the game.
    void set_event_hook(std::function<bool(const void* event)> hook) { event_hook_ = std::move(hook); }
    // Input since the last call in the order it arrived. Empty unless WindowOptions::events is set; then call it every
    // frame, the list grows until somebody takes it. Keys without a virtual key (vk_from_key() is 0) are left out.
    std::vector<WindowEvent> take_events();
    // Asked once for every request to close the window (close button, end of the session, Esc with
    // set_escape_closes). false: the window stays open. Called by pump_messages() after all pending events.
    void set_close_query(std::function<bool()> ask) { close_query_ = std::move(ask); }
    // Sleeps until an event is there for pump_messages(), at most this long.
    static void wait(int milliseconds);
    // Shows an image of w x h pixels, format 0xAARRGGBB (alpha is ignored), rows w * 4 bytes apart. Throws
    // std::logic_error in a window with OpenGL.
    void present(const uint32_t* argb_pixels, int w, int h);
    // The performance display (re/perf.h) that present() draws on top, nullptr for none. The display must live as long
    // as it is set. Windows with OpenGL draw it themselves.
    void set_overlay(re::perf::Display* overlay) { overlay_ = overlay, overlay_revision_ = 0; }

    // true in background mode: nothing is drawn, nothing is grabbed.
    bool background() const { return background_; }
    static constexpr bool supports_unfocused_input() { return false; }

    // ---- OpenGL (only with GlConfig, otherwise std::logic_error) ----
    // Draw into 0,0,width(),height() (real pixels); take_resized() tells when to set the viewport again.
    // Shows what was drawn. Does nothing in background mode.
    void swap();
    // Makes the context current again, after the game used another one or on another thread.
    void make_current();
    // false if the driver refuses. In background mode it stays off and the answer is true.
    bool set_vsync(bool on);
    // The SDL_GLContext, nullptr in a window without OpenGL.
    void* gl_context() const { return gl_context_; }
    // Address of an OpenGL function, nullptr if unknown. Needs a current context.
    static void* gl_proc(const char* name);

    // ---- Display ----
    void set_title(const std::string& title);
    // Picture of the window, 0xAARRGGBB, rows w * 4 bytes apart: title bar and taskbar, on macOS the icon of the
    // program in the Dock, which is a generic one for a program without an app bundle.
    void set_icon(const std::uint32_t* argb_pixels, int w, int h);
    // Size of the client area in real pixels, centered on the screen of the window. The constructor takes points, which
    // are larger on high-DPI screens: use this for a size stored from width() and height(). No effect in full screen
    // and for a tile.
    void set_client_size(int w, int h);

    // Fixed client pixels in Windowed mode. An unavailable size leaves the window as it was.
    // In fullscreen remember the choice and apply it on return to Windowed.
    bool set_window_size(WindowSize size);
    bool window_size_unavailable() const { return window_size_unavailable_; }
    bool take_window_size_reset() { return std::exchange(window_size_reset_, false); }
    // Never true in background mode, so a run in the background goes on drawing.
    bool minimized() const;
    // Largest whole factor with which a window for src_w x src_h including its frame fits the usable desktop area
    // (at least 1). Initializes video for the call; background_env as in the constructor.
    static int fitting_scale(int src_w, int src_h, const char* background_env = "ANVIL_BACKGROUND");
    // Modes of the monitor the window is on, of the primary monitor for nullptr (works before a window exists).
    // Largest first, each one once. Empty if the system tells none.
    static std::vector<DisplayMode> display_modes(SDL_Window* window = nullptr);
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
    // true once for every press of Alt+Enter (Option+Enter, Cmd+Enter) if WindowOptions::alt_enter_switches is false.
    // Always false for a tile.
    bool take_alt_enter();
    // integer: enlarge by whole factors (otherwise fit); blur_borders: blurred borders (otherwise black).
    // zoom: zero for automatic, or a fixed whole factor (see re::fit_view).
    void set_presentation(bool integer, bool blur_borders, int zoom = 0) {
        integer_ = integer;
        blur_ = blur_borders;
        zoom_ = zoom;
    }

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
    // Relative motion since the last call, in the units of the system: for looking around, not for placing a pointer.
    // Motion from before the window lost the focus is dropped. When looking around begins, call it once and ignore the
    // result. The motion ends at the edge of the screen, unless the mouse is confined and the pointer hidden: then the
    // pointer is held from the first call on until the mouse is no longer confined, and the motion has no end.
    void mouse_delta(int& dx, int& dy);

    // ---- Keyboard events ----
    // Typed characters, for name fields and chat: take_text() and the Text events of take_events(). Off by default;
    // switching off drops what take_text() has not read.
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
    bool mouse_middle() const { return mouse_middle_; }
    // true as soon as the mouse moved over the window once (before that the position is unknown).
    bool mouse_seen() const { return mouse_seen_; }
    // Esc closes the window (default). A game menu needs Esc as the "back" key.
    void set_escape_closes(bool on) { escape_closes_ = on; }

private:
    // Creates only the SDL window; the public constructors add the renderer or the OpenGL context.
    Window(const std::string& title, int client_w, int client_h, const WindowOptions& options, bool background,
           const GlConfig* gl);

    friend struct WindowTestAccess;            // tests/test_sdl_window.cpp hands events in directly
    void handle_event(const void* sdl_event);  // SDL_Event
    void handle_window_event(int kind);        // SDL_WindowEventID
    void handle_key_down(const void* sdl_event);
    void handle_key_up(const void* sdl_event);
    void handle_text(const char* utf8);
    void handle_button(const void* sdl_event);
    void release_input();  // the focus is gone: nothing is held any more
    void add_event(WindowEvent event);
    void add_event(WindowEvent event, int sdl_modifiers);
    void add_control_code(int virtual_key);  // Text event of Backspace, Tab, Enter, Esc
    void client_pixels(int point_x, int point_y, int& x, int& y) const;
    void show_with_placement(const WindowOptions& options);
    void remember_placement();
    bool apply_window_size(WindowSize size);
    void apply_requested_window_size();
    void update_size();  // width_, height_ in real pixels
    void release_mouse();
    void update_clip();
    void update_relative_mouse();
    void draw_backdrop(const uint32_t* argb_pixels, int w, int h);
    void draw_overlay();

    void* window_ = nullptr;      // SDL_Window*
    void* renderer_ = nullptr;    // SDL_Renderer*
    void* gl_context_ = nullptr;  // SDL_GLContext, instead of the renderer
    void* texture_ = nullptr;     // SDL_Texture*, memory of the shown image
    void* backdrop_tex_ = nullptr;
    int texture_w_ = 0, texture_h_ = 0;
    int backdrop_w_ = 0, backdrop_h_ = 0;
    re::perf::Display* overlay_ = nullptr;
    void* overlay_tex_ = nullptr;  // SDL_Texture*
    int overlay_w_ = 0, overlay_h_ = 0;
    std::uint32_t overlay_revision_ = 0;
    int width_ = 0;
    int height_ = 0;
    std::function<bool(const void*)> event_hook_;
    std::function<bool()> close_query_;
    std::vector<WindowEvent> events_;
    bool events_wanted_ = false;
    bool background_ = false;
    bool hidden_ = false;  // background mode or WindowOptions::visible = false
    bool close_requested_ = false;
    bool closed_ = false;
    bool keys_[256] = {};
    int mouse_x_ = 0;
    int mouse_y_ = 0;
    bool mouse_left_ = false;
    bool mouse_right_ = false;
    bool mouse_middle_ = false;
    bool mouse_seen_ = false;
    int mouse_dx_ = 0, mouse_dy_ = 0;
    bool escape_closes_ = true;
    float wheel_ = 0;        // in kWheelNotch units, the part below one unit stays for the next call
    float event_wheel_ = 0;  // the same for the Wheel events
    int plus_minus_ = 0;
    bool text_input_ = false;
    std::string text_;
    bool resized_ = false;
    bool tiled_ = false;
    WindowPlacementFile placement_;
    WindowSize window_size_{};
    bool window_size_unavailable_ = false;
    bool window_size_reset_ = false;
    Rect automatic_bounds_{};
    WindowSize fixed_points_{};
    WindowPlacement windowed_placement_ = {};

    WindowMode mode_ = WindowMode::Windowed;
    WindowMode fullscreen_kind_ = WindowMode::Borderless;
    bool mode_changed_ = false;
    bool alt_enter_switches_ = true;
    int alt_enter_presses_ = 0;
    int zoom_ = 0;
    bool integer_ = true;
    bool blur_ = true;
    int src_w_ = 0, src_h_ = 0;  // last shown image
    std::vector<uint32_t> backdrop_;

    bool cursor_hidden_ = false;
    bool active_ = false;
    bool focus_lost_told_ = false;  // minimizing and losing the focus give one FocusLost
    re::Rect planned_rect_ = {};
    int exclusive_w_ = 0, exclusive_h_ = 0;
    int windowed_x_ = 0, windowed_y_ = 0, windowed_w_ = 0, windowed_h_ = 0;  // before full screen, in points
    re::Rect clip_rect_ = {};
    bool clip_valid_ = false;
    bool want_clip_ = false;
    bool armed_ = false;  // window mode: after a click into the image
    bool clipped_ = false;
    bool delta_used_ = false;  // mouse_delta() was called since the mouse is confined
    bool relative_ = false;
};

}  // namespace re::sdl
