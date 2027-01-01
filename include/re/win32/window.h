// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Main window on Win32 (Windows XP and up), the twin of re/sdl/window.h: the same names with the same meaning, so game
// code can use re::Window (re/window.h) on every system. Nothing in here knows a game: the game hands over finished
// pixels, draws with OpenGL or draws into handle().
// Does not include <windows.h>.
#pragma once
#include <cstdint>
#include <exception>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "re/gamepad.h"
#include "re/settings_keys.h"
#include "re/vk.h"
#include "re/window_placement.h"
#include "re/window_types.h"

struct HWND__;  // NOLINT(bugprone-reserved-identifier): the name <windows.h> gives it

namespace re::perf {
class Display;
}

namespace re::win32 {

// Main window with message pump, key and mouse state. All sizes are real pixels, texts are UTF-8. Alt+Enter switches
// between window and full screen. The icon is resource 1 of the program. Create, pump and destroy it on one thread.
//
// Background mode (environment variable named by WindowOptions::background_env, any value except empty and "0"; for
// automatic test runs while somebody works on the machine): the window is shown outside all screens, so a renderer
// works as usual, but it is never activated or minimised; mode changes are only recorded and the mouse is never
// captured. A click on its taskbar button brings it onto the screen, its close button sends it away again.
class Window {
public:
    // client_w, client_h: size of the client area in pixels; a tile sets the outer size instead.
    // Throws std::runtime_error if the system gives no window.
    Window(const std::string& title_utf8, int client_w, int client_h, const WindowOptions& options = {});
    // Window with an OpenGL context instead of present(): the game draws with OpenGL and calls swap(); everything else
    // is the same. The context is current when the constructor returns and lives as long as the window. A window that
    // is not on the screen has no reliable content: draw into a framebuffer object then. opengl32.dll is loaded here, a
    // program that never comes here runs without it. Throws std::runtime_error if the system has no such context.
    Window(const std::string& title_utf8, int client_w, int client_h, const GlConfig& gl,
           const WindowOptions& options = {});
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Handles all pending messages of the thread. false as soon as the window was closed; the window itself lives until
    // the destructor. Throws what the hook or the paint callback threw since the last call.
    bool pump_messages();
    // Sees every message before the window does, in order, inside the window procedure: also those that never pass a
    // message loop (WM_ACTIVATE, WM_SIZE, WM_KILLFOCUS). msg is a const MSG*. true: handled, the procedure returns 0.
    void set_event_hook(std::function<bool(const void* msg)> hook) { event_hook_ = std::move(hook); }
    // Draws the client area when Windows asks for it, also while the user drags the frame and pump_messages() does not
    // return. Without it the area is filled black then.
    void set_paint(std::function<void()> paint) { paint_ = std::move(paint); }
    // The window procedure. Public so that tests can hand in messages without a message loop.
    std::intptr_t handle_message(unsigned msg, std::uintptr_t wparam, std::intptr_t lparam);
    // Input since the last call in the order it arrived. Empty unless WindowOptions::events is set; then call it every
    // frame, the list grows until somebody takes it.
    std::vector<WindowEvent> take_events() { return std::exchange(events_, {}); }
    // Asked once for every request to close the window (close button, Alt+F4, Esc with set_escape_closes). false: the
    // window stays open. Called by pump_messages() after all pending messages. Only the end of the session asks inside
    // the window procedure, because Windows waits for the answer; false holds the end of the session up.
    void set_close_query(std::function<bool()> ask) { close_query_ = std::move(ask); }
    // Sleeps until a message is there for pump_messages(), at most this long.
    static void wait(int milliseconds);

    HWND__* handle() const { return handle_; }
    void* native_handle() const { return handle_; }
    bool background() const { return background_; }
    static constexpr bool supports_unfocused_input() { return true; }

    // Shows an image of w x h pixels with GDI, format 0xAARRGGBB (alpha is ignored), rows w * 4 bytes apart: centered,
    // the aspect ratio stays. Windows does not keep it: a window that does not call this every frame calls it again
    // from the callback of set_paint(). Does nothing while the window is minimised.
    // Throws std::logic_error in a window with OpenGL.
    void present(const std::uint32_t* argb_pixels, int w, int h);
    // integer: enlarge by whole factors (otherwise fit); blur_borders: blurred borders (otherwise black). Both are on.
    // zoom: zero for automatic, or a fixed whole factor (see re::fit_view).
    void set_presentation(bool integer, bool blur_borders, int zoom = 0) {
        integer_ = integer;
        blur_ = blur_borders;
        zoom_ = zoom;
    }
    // The performance display (re/perf.h) that present() draws on top, nullptr for none. The display must live as long
    // as it is set. A renderer of the game draws it itself.
    void set_overlay(re::perf::Display* overlay) { overlay_ = overlay; }

    // ---- OpenGL (only with GlConfig, otherwise std::logic_error) ----
    // Draw into 0,0,width(),height(); take_resized() tells when to set the viewport again.
    // Shows what was drawn. Does nothing while the window is not shown (WindowOptions::visible = false).
    void swap();
    // Makes the context current again, after the game used another one or on another thread.
    void make_current();
    // For the current context. false if the driver refuses. In background mode it stays off and the answer is true.
    bool set_vsync(bool on);
    // The HGLRC, nullptr in a window without OpenGL.
    void* gl_context() const { return gl_context_; }
    // Address of an OpenGL function, nullptr if unknown. Needs a current context.
    static void* gl_proc(const char* name);

    // ---- Display ----
    void set_title(const std::string& title_utf8);
    // Picture of the window in title bar and taskbar instead of resource 1, 0xAARRGGBB, rows w * 4 bytes apart.
    void set_icon(const std::uint32_t* argb_pixels, int w, int h);
    // Size of the client area, centered on the screen of the window. No effect in full screen and for a tile.
    void set_client_size(int w, int h);

    // Fixed client pixels in Windowed mode. An unavailable size leaves the window as it was.
    // In fullscreen remember the choice and apply it on return to Windowed.
    bool set_window_size(WindowSize size);
    bool window_size_unavailable() const { return window_size_unavailable_; }
    bool take_window_size_reset() { return std::exchange(window_size_reset_, false); }
    // Never true in background mode, so a run in the background goes on drawing.
    bool minimized() const;
    int width() const { return width_; }
    int height() const { return height_; }
    // true if width() or height() changed since the last call, whatever the reason.
    bool take_resized() { return std::exchange(resized_, false); }
    // Largest whole factor with which a window for src_w x src_h including its frame fits the usable area of the
    // primary screen (at least 1). background_env is only there for the twin.
    static int fitting_scale(int src_w, int src_h, const char* background_env = "ANVIL_BACKGROUND");
    // Modes of the monitor the window is on, of the primary monitor for nullptr (works before a window exists).
    // Largest first, each one once. Empty if the system tells none.
    static std::vector<DisplayMode> display_modes(HWND__* window = nullptr);

    // Borderless covers the monitor the window is on, Windowed goes back to where the window was. Exclusive also sets
    // the display mode of that monitor (set_exclusive_size). While another program is in front the desktop has its own
    // mode back and the window is minimised. If the monitor has no such mode, Exclusive looks like Borderless. With
    // WindowOptions::renderer_exclusive the window leaves the display alone: the renderer changes it and sizes the
    // window. No effect for a tile.
    void set_mode(WindowMode m);
    WindowMode mode() const { return mode_; }
    // Which full screen Alt+Enter picks from the window (borderless or exclusive).
    void set_fullscreen_kind(WindowMode m) {
        fullscreen_kind_ = m == WindowMode::Exclusive ? m : WindowMode::Borderless;
    }
    // Display mode of Exclusive: the closest size the monitor has, with a refresh rate up to that of the desktop. 0, 0
    // (default): the largest whole multiple of the picture (set_content_size, present) that is a mode and not larger
    // than the desktop. In Exclusive a new size counts at once. Not in re::sdl::Window: code for both
    // calls it inside #ifdef _WIN32.
    void set_exclusive_size(int w, int h);
    // The display mode the window has set, 0 if none: outside Exclusive, in background mode, while another program is
    // in front.
    int exclusive_width() const { return exclusive_w_; }
    int exclusive_height() const { return exclusive_h_; }
    // true if Alt+Enter switched the mode since the last call (to store the setting).
    bool take_mode_changed() { return std::exchange(mode_changed_, false); }
    // true once for every press of Alt+Enter if WindowOptions::alt_enter_switches is false. Always false for a tile.
    bool take_alt_enter();
    // Size of the picture the game shows; after a present() the one shown last counts.
    void set_content_size(int w, int h) { content_w_ = w, content_h_ = h; }
    // Outer rectangle on the screen; for a window that is not shown and in background mode the one it would have.
    re::Rect planned_rect() const;
    WindowMode planned_mode() const { return mode_; }

    // ---- Mouse ----
    // Keep the mouse in the window while want holds, the window is in front and (in window mode) it was clicked once
    // since activation. Call every frame; losing focus, minimizing and dragging the frame release the mouse at once.
    void set_mouse_confined(bool want);
    // Where the mouse is held, in client pixels; false: mouse free.
    bool clip_rect(re::Rect& r) const;
    // Hide the system pointer over the client area when the game draws its own.
    void set_cursor_hidden(bool hidden);
    // Position in window pixels.
    int mouse_x() const { return mouse_x_; }
    int mouse_y() const { return mouse_y_; }
    // Position in the shown image of size src_w x src_h (clamped to the image).
    void mouse_in(int src_w, int src_h, int& x, int& y) const;
    bool mouse_left() const { return mouse_left_; }
    bool mouse_right() const { return mouse_right_; }
    bool mouse_middle() const { return mouse_middle_; }
    // true as soon as the mouse moved over the window once (before that the position is unknown).
    bool mouse_seen() const { return mouse_seen_; }
    // Relative motion since the last call in pixels: for looking around, not for placing a pointer. Motion from before
    // the window lost the focus is dropped. When looking around begins, call it once and ignore the result. The motion
    // ends at the edge of the screen, unless the mouse is confined and the pointer hidden: then the pointer is held in
    // the middle from the first call on until the mouse is no longer confined, and the motion has no end.
    void mouse_delta(int& dx, int& dy);
    // Wheel movement since the last call, kWheelNotch per notch, positive away from the user.
    int take_wheel() { return std::exchange(wheel_, 0); }

    // ---- Keyboard ----
    bool key_down(int vk) const { return keys_[vk & 0xff]; }
    void set_unfocused_input(bool enabled) { unfocused_input_ = enabled; }
    // Call only for a bound gameplay key. Pass the current menu, quick-save and quick-load keys in foreground_only.
    // The usual key and event APIs still only see window input. Hidden and background windows never poll global keys.
    bool gameplay_key_down(int vk, std::initializer_list<int> foreground_only) const;
    // For gameplay. For menus and shortcuts use the focus-gated re::win32::read_gamepad instead.
    GamepadState read_gameplay_gamepad(int seat) const;
    // Esc closes the window (default). A game menu needs Esc as the "back" key.
    void set_escape_closes(bool on) { escape_closes_ = on; }
    // Typed characters, for name fields and chat: take_text() and the Text events of take_events(). Off by default;
    // switching off drops what take_text() has not read. While it is on, a key that gives a character together with
    // AltGr is only reported as that character. The Ctrl that Windows adds to AltGr is never reported.
    void set_text_input(bool on);
    // Characters typed since the last call as UTF-8, without control characters. At most 256 bytes are kept.
    std::string take_text() { return std::exchange(text_, {}); }
    // Presses of + minus presses of - since the last call, main keyboard and number pad, without key repeat.
    int take_plus_minus() { return std::exchange(plus_minus_, 0); }

private:
    friend struct WindowProcedure;  // win32/window.cpp

    // Not shown yet. gl: nullptr without OpenGL.
    Window(const std::string& title_utf8, int client_w, int client_h, const WindowOptions& options, const GlConfig* gl);
    void show(const WindowOptions& options);
    void create_gl(const GlConfig& gl);  // win32/window_gl.cpp, like the next one
    void destroy_gl();

    std::intptr_t process(unsigned msg, std::uintptr_t wparam, std::intptr_t lparam);
    void rethrow();
    void reveal(bool show);
    void on_key_down(unsigned msg, int vk, std::intptr_t lparam);
    void track_alt_gr(unsigned msg, int vk, std::intptr_t lparam);
    void on_alt_enter(bool repeat);
    void on_key_up(int vk, std::intptr_t lparam);
    void take_back_key(int vk);
    void on_char(int utf16, bool repeat);
    void on_mouse_move(int x, int y);
    void on_button(int vk, bool down, int x, int y);
    void on_size(int w, int h, bool maximized);
    void on_focus();
    void on_program_active(bool active);
    void release_keys();   // a menu or a dragged frame takes the keyboard: KeyUp for every held key
    void release_input();  // the focus is gone: nothing is held any more
    void add_event(WindowEvent event);
    void release_mouse();
    void update_clip();
    void warp_pointer(int x, int y);
    void free_pointer();
    void cover_monitor();
    bool changes_display() const;
    void switch_display();
    void restore_display();
    void remember_placement();
    bool apply_window_size(WindowSize size);
    void apply_requested_window_size();

    HWND__* handle_ = nullptr;
    void* icon_ = nullptr;   // HICON of set_icon()
    void* gl_dc_ = nullptr;  // HDC, belongs to the window
    void* gl_context_ = nullptr;
    std::function<bool(const void*)> event_hook_;
    std::function<void()> paint_;
    std::function<bool()> close_query_;
    std::exception_ptr error_;  // the first one of a callback, until pump_messages()

    bool unfocused_input_ = settings::kUnfocusedInputDefault;
    bool background_ = false;
    bool hidden_ = false;  // background mode or WindowOptions::visible = false
    bool offscreen_ = false;
    bool revealed_ = false;  // a background window that was called onto the screen
    bool tiled_ = false;
    WindowPlacementFile placement_;
    WindowSize window_size_{};
    bool window_size_unavailable_ = false;
    bool window_size_reset_ = false;
    Rect automatic_bounds_{};
    WindowSize drag_start_{};
    bool dragging_edge_ = false;
    bool placement_maximized_ = false;  // the last windowed show state before minimization
    bool oversize_ = false;
    bool renderer_exclusive_ = false;
    bool close_requested_ = false;
    bool closed_ = false;
    int width_ = 0, height_ = 0;
    bool resized_ = false;
    int content_w_ = 0, content_h_ = 0;
    int zoom_ = 0;
    bool integer_ = true, blur_ = true;
    std::vector<std::uint32_t> backdrop_;
    re::perf::Display* overlay_ = nullptr;

    WindowMode mode_ = WindowMode::Windowed;
    WindowMode fullscreen_kind_ = WindowMode::Borderless;
    bool mode_changed_ = false;
    bool alt_enter_switches_ = true;
    int alt_enter_presses_ = 0;
    re::Rect windowed_rect_ = {};  // hidden: the planned window; shown: the place to go back to from full screen
    bool windowed_maximized_ = false;
    bool program_active_ = false;            // no window of another program is in front
    int want_w_ = 0, want_h_ = 0;            // set_exclusive_size()
    DisplayMode exclusive_mode_;             // for want_w_, want_h_ on display_device_, all zero: none
    bool exclusive_chosen_ = false;          // exclusive_mode_ is up to date
    int exclusive_w_ = 0, exclusive_h_ = 0;  // set now
    std::wstring display_device_;            // the monitor of exclusive_mode_
    std::vector<DisplayMode> device_modes_;  // of display_device_, kept because asking takes long

    std::vector<WindowEvent> events_;
    bool events_wanted_ = false;
    bool active_ = false;
    bool focus_lost_told_ = false;  // minimizing and losing the focus give one FocusLost
    bool keys_[256] = {};
    bool alt_gr_ = false;
    int last_key_down_ = 0;  // 0 after a KeyUp
    long last_key_time_ = 0;
    bool escape_closes_ = true;
    int plus_minus_ = 0;
    bool text_input_ = false;
    int high_surrogate_ = 0;
    std::string text_;

    int mouse_x_ = 0, mouse_y_ = 0;
    bool mouse_left_ = false, mouse_right_ = false, mouse_middle_ = false;
    bool mouse_seen_ = false;
    bool mouse_inside_ = false;
    int last_x_ = 0, last_y_ = 0;  // of the last WM_MOUSEMOVE, valid while mouse_inside_
    int mouse_dx_ = 0, mouse_dy_ = 0;
    int wheel_ = 0;
    bool cursor_hidden_ = false;
    bool want_clip_ = false;
    bool armed_ = false;  // window mode: after a click into the client area
    bool clipped_ = false;
    bool delta_used_ = false;    // mouse_delta() was called since the mouse is confined
    bool pointer_held_ = false;  // in the middle, for motion without an end
};

}  // namespace re::win32
