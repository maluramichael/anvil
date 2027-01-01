// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Window and image output on SDL2: the image lives in a streaming texture, centered with the factor from
// re/viewport.h (nearest), borders black or blurred. Alt+Enter (Option+Enter, Cmd+Enter) switches between window and
// full screen. All sizes are real pixels: on high-DPI screens the window is half as large in points, so "enlarge by
// whole factors" stays whole. With GlConfig the window has an OpenGL context instead of the renderer and the texture.
#include "re/sdl/window.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "re/background.h"
#include "re/perf.h"
#include "re/sdl/keymap.h"
#include "re/viewport.h"

namespace re::sdl {
namespace {

constexpr size_t kMaxText = 256;  // bytes of typed text kept for take_text

SDL_Window* sdl_window(void* h) {
    return static_cast<SDL_Window*>(h);
}
SDL_Renderer* sdl_renderer(void* h) {
    return static_cast<SDL_Renderer*>(h);
}
SDL_Texture* sdl_texture(void* h) {
    return static_cast<SDL_Texture*>(h);
}

// SDL_InitSubSystem counts: every window and every query holds the video system while it lives.
void init_video(bool background) {
    // Background mode: no Dock entry, no foreground (SDL_MAC_BACKGROUND_APP before the first SDL_Init).
    if (background) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0)
        throw std::runtime_error(std::string("SDL video: ") + SDL_GetError());
}

bool background_from(const char* env) {
    return re::background_mode(env ? env : "ANVIL_BACKGROUND");
}

// Attributes for the next OpenGL window. They are global in SDL, so everything another window asked for goes first.
void request_gl(const GlConfig& gl) {
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, gl.major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, gl.minor);
    // Without core the profile stays open: macOS only gives 2.1 when no profile is named.
    if (gl.core) SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, gl.depth_bits);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, gl.stencil_bits);
}

WindowOptions simple_options(const re::Rect* tile, const char* background_env) {
    WindowOptions options;
    options.tile = tile;
    options.background_env = background_env;
    return options;
}

bool is_control_code(int code_point) {
    return code_point < 32 || code_point == 127;
}

// Reads one code point and moves p behind it. Broken bytes give the replacement character.
int next_code_point(const char*& p) {
    constexpr int kReplacement = 0xFFFD;
    const auto lead = static_cast<unsigned char>(*p++);
    if (lead < 0x80) return lead;
    const int more = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
    if (more == 0) return kReplacement;
    int code = lead & (0x3F >> more);
    for (int i = 0; i < more; ++i) {
        if ((*p & 0xC0) != 0x80) return kReplacement;  // also the end of the string
        code = code << 6 | (*p++ & 0x3F);
    }
    return code;
}

// SDL desktop bounds, position and client size use the same units even on high-DPI screens. The drawable can
// have more pixels, but a change in backing scale alone should not change the on-screen size.
std::vector<WindowScreen> placement_screens(SDL_Window* window) {
    int top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
    std::vector<WindowScreen> screens;
    const int count = SDL_GetNumVideoDisplays();
    for (int i = 0; i < count; ++i) {
        SDL_Rect work = {};
        if (SDL_GetDisplayUsableBounds(i, &work) == 0)
            screens.push_back({{work.x + left, work.y + top, work.x + work.w - right, work.y + work.h - bottom}});
    }
    return screens;
}

Rect window_bounds(SDL_Window* window) {
    int x = 0, y = 0, w = 0, h = 0;
    SDL_GetWindowPosition(window, &x, &y);
    SDL_GetWindowSize(window, &w, &h);
    return {x, y, x + w, y + h};
}

void apply_window_bounds(SDL_Window* window, const Rect& bounds) {
    SDL_SetWindowSize(window, bounds.right - bounds.left, bounds.bottom - bounds.top);
    SDL_SetWindowPosition(window, bounds.left, bounds.top);
}

class VideoRef {
public:
    explicit VideoRef(bool background) { init_video(background); }
    ~VideoRef() { SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS); }
    VideoRef(const VideoRef&) = delete;
    VideoRef& operator=(const VideoRef&) = delete;
};

}  // namespace

void show_error_box(const char* title, const char* text) {
    std::fprintf(stderr, "%s: %s\n", title, text);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, nullptr);
}

Window::Window(const std::string& title, int client_w, int client_h, const WindowOptions& options, bool background,
               const GlConfig* gl)
    : events_wanted_(options.events),
      background_(background),
      hidden_(background || !options.visible),
      placement_(options.placement_file, !hidden_ && !options.tile),
      alt_enter_switches_(options.alt_enter_switches) {
    init_video(hidden_);
    const re::Rect* tile = options.tile;
    tiled_ = tile != nullptr;
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (hidden_ || placement_.enabled() || !options.window_size.automatic()) flags |= SDL_WINDOW_HIDDEN;
    if (gl) {
        flags |= SDL_WINDOW_OPENGL;
        request_gl(*gl);  // SDL picks the pixel format with the window, so before it is created
    }
    int x = SDL_WINDOWPOS_CENTERED, y = SDL_WINDOWPOS_CENTERED;
    int w = client_w, h = client_h;
    if (tile) x = tile->left, y = tile->top, w = tile->right - tile->left, h = tile->bottom - tile->top;
    window_ = SDL_CreateWindow(title.c_str(), x, y, w, h, flags);
    if (!window_) {
        const std::string error = SDL_GetError();
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS);
        throw std::runtime_error("Could not create the window: " + error);
    }
    if (const auto saved = placement_.saved()) {
        const auto screens = placement_screens(sdl_window(window_));
        const Rect fallback{0, 0, w, h};
        const auto restored =
            restore_window_placement(*saved, screens, options.explicit_size ? fallback : Rect{}, fallback);
        if (restored.bounds.right > restored.bounds.left) {
            apply_window_bounds(sdl_window(window_), restored.bounds);
            windowed_placement_ = restored;
        }
    }
    // SDL2 switches text input on with the video system, so macOS treats the window as a text field and shows the
    // accent popup when a key is held. Off until set_text_input(true), as text_input_ says.
    SDL_StopTextInput();
    width_ = client_w, height_ = client_h;
    src_w_ = client_w, src_h_ = client_h;
    planned_rect_ = {x, y, x + w, y + h};
    active_ = !hidden_;
}

// The public constructors delegate: when they throw, the destructor cleans up.
Window::Window(const std::string& title, int client_w, int client_h, const re::Rect* tile, const char* background_env)
    : Window(title, client_w, client_h, simple_options(tile, background_env)) {}

Window::Window(const std::string& title, int client_w, int client_h, const GlConfig& gl, const re::Rect* tile,
               const char* background_env)
    : Window(title, client_w, client_h, gl, simple_options(tile, background_env)) {}

Window::Window(const std::string& title, int client_w, int client_h, const WindowOptions& options)
    : Window(title, client_w, client_h, options, background_from(options.background_env), nullptr) {
    SDL_Window* win = sdl_window(window_);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");  // nearest
    renderer_ = SDL_CreateRenderer(win, -1, background_ ? SDL_RENDERER_SOFTWARE : SDL_RENDERER_ACCELERATED);
    if (!renderer_) renderer_ = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer_) throw std::runtime_error(std::string("Could not create the renderer: ") + SDL_GetError());
    show_with_placement(options);
    update_size();
    resized_ = false;  // the first size is no change
}

Window::Window(const std::string& title, int client_w, int client_h, const GlConfig& gl, const WindowOptions& options)
    : Window(title, client_w, client_h, options, gl.background || background_from(options.background_env), &gl) {
    gl_context_ = SDL_GL_CreateContext(sdl_window(window_));
    if (!gl_context_) throw std::runtime_error(std::string("Could not create the OpenGL context: ") + SDL_GetError());
    make_current();
    set_vsync(gl.vsync);
    show_with_placement(options);
    update_size();
    resized_ = false;  // the first size is no change
}

void Window::show_with_placement(const WindowOptions& options) {
    SDL_Window* win = sdl_window(window_);
    if (!hidden_ && (placement_.enabled() || !options.window_size.automatic())) SDL_ShowWindow(win);
    if (!tiled_ && options.window_size.valid() && !options.window_size.automatic()) {
        window_size_ = options.window_size;
        apply_requested_window_size();
    }
    if (placement_.enabled()) {
        windowed_placement_.bounds = window_bounds(win);
        if (windowed_placement_.maximized && (window_size_.automatic() || window_size_unavailable_))
            SDL_MaximizeWindow(win);
    }
}

void Window::remember_placement() {
    if (!placement_.enabled() || mode_ != WindowMode::Windowed) return;
    SDL_Window* win = sdl_window(window_);
    const Uint32 flags = SDL_GetWindowFlags(win);
    if (flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIDDEN)) return;
    if (!(flags & SDL_WINDOW_MINIMIZED)) {
        windowed_placement_.maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
        if (!windowed_placement_.maximized) windowed_placement_.bounds = window_bounds(win);
    }
    placement_.remember(windowed_placement_, mode_, !window_size_.automatic());
}

Window::~Window() {
    if (window_) remember_placement();
    if (!placement_.save()) std::fputs("Could not save game window placement\n", stderr);
    release_mouse();
    if (overlay_tex_) SDL_DestroyTexture(sdl_texture(overlay_tex_));
    if (backdrop_tex_) SDL_DestroyTexture(sdl_texture(backdrop_tex_));
    if (texture_) SDL_DestroyTexture(sdl_texture(texture_));
    if (renderer_) SDL_DestroyRenderer(sdl_renderer(renderer_));
    if (gl_context_) SDL_GL_DeleteContext(gl_context_);
    if (window_) SDL_DestroyWindow(sdl_window(window_));
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS);
}

int Window::fitting_scale(int src_w, int src_h, const char* background_env) {
    if (src_w <= 0 || src_h <= 0) return 1;
    VideoRef video(background_from(background_env));
    SDL_Rect usable = {};
    if (SDL_GetDisplayUsableBounds(0, &usable) != 0) return 1;
    // Window frame (title bar) in points, roughly: SDL only reports it after the window exists.
    constexpr int kFrame = 40;
    for (int k = 8; k > 1; --k)
        if (src_w * k <= usable.w && src_h * k + kFrame <= usable.h) return k;
    return 1;
}

bool Window::pump_messages() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) handle_event(&e);
    remember_placement();
    // SDL reports the close button of the last window twice (window event and SDL_QUIT): one question for both.
    if (std::exchange(close_requested_, false) && (!close_query_ || close_query_())) closed_ = true;
    // Hide the pointer when the game draws its own.
    const bool shown = SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE;
    if (shown == cursor_hidden_) SDL_ShowCursor(cursor_hidden_ ? SDL_DISABLE : SDL_ENABLE);
    update_clip();
    return !closed_;
}

void Window::handle_event(const void* ev) {
    if (event_hook_ && event_hook_(ev)) return;
    const SDL_Event& e = *static_cast<const SDL_Event*>(ev);
    switch (e.type) {
        case SDL_QUIT:
            close_requested_ = true;
            break;
        case SDL_WINDOWEVENT:
            handle_window_event(e.window.event);
            break;
        case SDL_KEYDOWN:
            handle_key_down(ev);
            break;
        case SDL_KEYUP:
            handle_key_up(ev);
            break;
        case SDL_TEXTINPUT:
            if (text_input_) handle_text(e.text.text);
            break;
        case SDL_MOUSEWHEEL: {
#if SDL_VERSION_ATLEAST(2, 0, 18)
            const float notches = e.wheel.preciseY;
#else
            const float notches = float(e.wheel.y);
#endif
            const float units = (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -notches : notches) * float(kWheelNotch);
            wheel_ += units;
            event_wheel_ += units;
            WindowEvent event;
            event.type = WindowEvent::Type::Wheel;
            event.x = mouse_x_, event.y = mouse_y_;
            event.value = int(event_wheel_);
            event_wheel_ -= float(event.value);
            if (event.value != 0) add_event(event);
            break;
        }
        case SDL_MOUSEMOTION: {
            client_pixels(e.motion.x, e.motion.y, mouse_x_, mouse_y_);
            mouse_seen_ = true;
            mouse_dx_ += e.motion.xrel, mouse_dy_ += e.motion.yrel;
            WindowEvent event;
            event.type = WindowEvent::Type::MouseMove;
            event.x = mouse_x_, event.y = mouse_y_;
            add_event(event);
            break;
        }
        case SDL_MOUSEBUTTONDOWN:
            client_pixels(e.button.x, e.button.y, mouse_x_, mouse_y_);
            mouse_seen_ = true;
            armed_ = true;  // window mode: only a click into the image captures the mouse
            handle_button(ev);
            break;
        case SDL_MOUSEBUTTONUP:
            handle_button(ev);
            break;
        default:
            break;
    }
}

void Window::handle_window_event(int kind) {
    WindowEvent event;
    switch (kind) {
        case SDL_WINDOWEVENT_CLOSE:
            close_requested_ = true;
            break;
        case SDL_WINDOWEVENT_RESIZED: {
            SDL_Window* win = sdl_window(window_);
            const auto flags = SDL_GetWindowFlags(win);
            WindowSize points;
            SDL_GetWindowSize(win, &points.width, &points.height);
            if (mode_ == WindowMode::Windowed && !window_size_.automatic() && !fixed_points_.automatic() &&
                !(flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)) &&
                points != fixed_points_) {
                window_size_ = fixed_points_ = {};
                automatic_bounds_ = {};
                window_size_unavailable_ = false;
                window_size_reset_ = true;
            }
            update_size();
            break;
        }
        case SDL_WINDOWEVENT_SIZE_CHANGED:
            update_size();
            break;
        case SDL_WINDOWEVENT_DISPLAY_CHANGED:
            if (mode_ == WindowMode::Windowed) apply_requested_window_size();
            break;
        case SDL_WINDOWEVENT_LEAVE:
            event.type = WindowEvent::Type::MouseLeave;
            add_event(event);
            break;
        case SDL_WINDOWEVENT_FOCUS_GAINED:
            active_ = true;
            focus_lost_told_ = false;
            event.type = WindowEvent::Type::FocusGained;
            add_event(event);
            break;
        case SDL_WINDOWEVENT_FOCUS_LOST:
        case SDL_WINDOWEVENT_MINIMIZED:
            release_input();
            break;
        default:
            break;
    }
}

void Window::release_input() {
    active_ = false;
    for (bool& k : keys_) k = false;
    mouse_left_ = mouse_right_ = mouse_middle_ = false;
    mouse_dx_ = mouse_dy_ = 0;
    release_mouse();
    armed_ = false;
    if (focus_lost_told_) return;
    focus_lost_told_ = true;
    WindowEvent event;
    event.type = WindowEvent::Type::FocusLost;
    add_event(event);
}

void Window::handle_key_down(const void* ev) {
    const SDL_KeyboardEvent& e = static_cast<const SDL_Event*>(ev)->key;
    const SDL_Keycode key = e.keysym.sym;
    // Alt+Enter (Option) and Cmd+Enter switch between window and full screen without the game seeing Enter.
    if ((key == SDLK_RETURN || key == SDLK_KP_ENTER) && (e.keysym.mod & (KMOD_ALT | KMOD_GUI))) {
        if (e.repeat || tiled_) return;
        if (alt_enter_switches_) {
            set_mode(mode_ == WindowMode::Windowed ? fullscreen_kind_ : WindowMode::Windowed);
            mode_changed_ = true;
        } else {
            ++alt_enter_presses_;
        }
        return;
    }
    const int vk = vk_from_key(key);
    if (!vk) return;
    keys_[vk & 0xff] = true;
    if (!e.repeat) {
        if (vk == kVkOemPlus || vk == kVkAdd) ++plus_minus_;
        if (vk == kVkOemMinus || vk == kVkSubtract) --plus_minus_;
    }
    if (vk == kVkEscape && escape_closes_) close_requested_ = true;
    WindowEvent event;
    event.type = WindowEvent::Type::KeyDown;
    event.key = vk;
    event.repeat = e.repeat != 0;
    add_event(event, e.keysym.mod);
    if (text_input_) add_control_code(vk);
}

void Window::handle_key_up(const void* ev) {
    const SDL_KeyboardEvent& e = static_cast<const SDL_Event*>(ev)->key;
    const int vk = vk_from_key(e.keysym.sym);
    if (!vk || !std::exchange(keys_[vk & 0xff], false)) return;
    WindowEvent event;
    event.type = WindowEvent::Type::KeyUp;
    event.key = vk;
    add_event(event, e.keysym.mod);
}

// SDL sends no text for these keys, Windows does (WM_CHAR): the events are the same on both.
void Window::add_control_code(int vk) {
    if (vk != kVkBack && vk != kVkTab && vk != kVkReturn && vk != kVkEscape) return;
    WindowEvent event;
    event.type = WindowEvent::Type::Text;
    event.value = vk;  // these virtual keys have the value of their control code
    add_event(event);
}

void Window::handle_text(const char* utf8) {
    std::string printable;
    for (const char* p = utf8; *p;) {
        const char* start = p;
        WindowEvent event;
        event.type = WindowEvent::Type::Text;
        event.value = next_code_point(p);
        add_event(event);
        if (!is_control_code(event.value)) printable.append(start, p);
    }
    if (text_.size() + printable.size() <= kMaxText) text_ += printable;
}

void Window::handle_button(const void* ev) {
    const SDL_MouseButtonEvent& e = static_cast<const SDL_Event*>(ev)->button;
    const bool down = e.type == SDL_MOUSEBUTTONDOWN;
    WindowEvent event;
    event.type = down ? WindowEvent::Type::ButtonDown : WindowEvent::Type::ButtonUp;
    bool* held = nullptr;
    if (e.button == SDL_BUTTON_LEFT) held = &mouse_left_, event.key = kVkLButton;
    if (e.button == SDL_BUTTON_RIGHT) held = &mouse_right_, event.key = kVkRButton;
    if (e.button == SDL_BUTTON_MIDDLE) held = &mouse_middle_, event.key = kVkMButton;
    if (!held) return;
    const bool was_held = std::exchange(*held, down);
    if (!down && !was_held) return;  // pressed before the window had the focus
    client_pixels(e.x, e.y, event.x, event.y);
    add_event(event);
}

void Window::add_event(WindowEvent event) {
    add_event(event, SDL_GetModState());
}

void Window::add_event(WindowEvent event, int sdl_modifiers) {
    if (!events_wanted_) return;
    event.shift = keys_[kVkShift] || (sdl_modifiers & KMOD_SHIFT) != 0;
    event.ctrl = keys_[kVkControl] || (sdl_modifiers & KMOD_CTRL) != 0;
    events_.push_back(event);
}

void Window::client_pixels(int point_x, int point_y, int& x, int& y) const {
    int w = 0, h = 0;
    SDL_GetWindowSize(sdl_window(window_), &w, &h);
    x = w > 0 ? int(double(point_x) * width_ / w) : point_x;
    y = h > 0 ? int(double(point_y) * height_ / h) : point_y;
}

void Window::present(const uint32_t* argb_pixels, int w, int h) {
    if (gl_context_) throw std::logic_error("present() in a window with OpenGL, use swap()");
    src_w_ = w, src_h_ = h;
    if (background_ || !argb_pixels || w <= 0 || h <= 0) return;  // background: nothing is drawn
    SDL_Renderer* ren = sdl_renderer(renderer_);
    if (!texture_ || texture_w_ != w || texture_h_ != h) {
        if (texture_) SDL_DestroyTexture(sdl_texture(texture_));
        texture_ = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (!texture_) throw std::runtime_error(std::string("Texture: ") + SDL_GetError());
        texture_w_ = w, texture_h_ = h;
    }
    SDL_UpdateTexture(sdl_texture(texture_), nullptr, argb_pixels, w * 4);

    update_size();
    const re::ViewRect r = re::fit_view(w, h, width_, height_, integer_, zoom_);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    const bool borders = r.x > 0 || r.y > 0 || r.x + r.w < width_ || r.y + r.h < height_;
    if (borders && blur_) draw_backdrop(argb_pixels, w, h);
    const SDL_Rect dst = {r.x, r.y, r.w, r.h};
    SDL_RenderCopy(ren, sdl_texture(texture_), nullptr, &dst);
    if (overlay_) draw_overlay();
    SDL_RenderPresent(ren);
}

// The border image is computed at a quarter of the resolution and stretched: it is blurred anyway.
void Window::draw_backdrop(const uint32_t* argb_pixels, int w, int h) {
    SDL_Renderer* ren = sdl_renderer(renderer_);
    const int bw = (width_ + 3) / 4, bh = (height_ + 3) / 4;
    re::make_backdrop(argb_pixels, w, h, bw, bh, backdrop_);
    if (!backdrop_tex_ || backdrop_w_ != bw || backdrop_h_ != bh) {
        if (backdrop_tex_) SDL_DestroyTexture(sdl_texture(backdrop_tex_));
        backdrop_tex_ = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, bw, bh);
        if (backdrop_tex_) SDL_SetTextureScaleMode(sdl_texture(backdrop_tex_), SDL_ScaleModeLinear);
        backdrop_w_ = bw, backdrop_h_ = bh;
    }
    if (!backdrop_tex_) return;
    SDL_UpdateTexture(sdl_texture(backdrop_tex_), nullptr, backdrop_.data(), bw * 4);
    SDL_RenderCopy(ren, sdl_texture(backdrop_tex_), nullptr, nullptr);
}

void Window::draw_overlay() {
    const re::perf::Image* i = overlay_->image(width_, height_);
    if (!i) return;
    SDL_Renderer* ren = sdl_renderer(renderer_);
    if (!overlay_tex_ || overlay_w_ != i->width || overlay_h_ != i->height) {
        if (overlay_tex_) SDL_DestroyTexture(sdl_texture(overlay_tex_));
        overlay_tex_ = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, i->width, i->height);
        if (!overlay_tex_) return;  // the game goes on without the display
        SDL_SetTextureBlendMode(sdl_texture(overlay_tex_), SDL_BLENDMODE_BLEND);
        overlay_w_ = i->width, overlay_h_ = i->height, overlay_revision_ = 0;
    }
    if (overlay_revision_ != i->revision) {
        SDL_UpdateTexture(sdl_texture(overlay_tex_), nullptr, i->pixels, i->width * 4);
        overlay_revision_ = i->revision;
    }
    const SDL_Rect dst = {i->x, i->y, i->width * i->scale, i->height * i->scale};
    SDL_RenderCopy(ren, sdl_texture(overlay_tex_), nullptr, &dst);
}

void Window::mouse_in(int src_w, int src_h, int& x, int& y) const {
    const re::ViewRect r = re::fit_view(src_w, src_h, width_, height_, integer_, zoom_);
    re::window_to_image(r, src_w, src_h, mouse_x_, mouse_y_, x, y);
}

// ---- OpenGL ----

void Window::swap() {
    if (!gl_context_) throw std::logic_error("swap() in a window without OpenGL, use present()");
    if (!background_) SDL_GL_SwapWindow(sdl_window(window_));
}

void Window::make_current() {
    if (!gl_context_) throw std::logic_error("make_current() in a window without OpenGL");
    if (SDL_GL_MakeCurrent(sdl_window(window_), gl_context_) != 0)
        throw std::runtime_error(std::string("OpenGL context: ") + SDL_GetError());
}

bool Window::set_vsync(bool on) {
    if (!gl_context_) throw std::logic_error("set_vsync() in a window without OpenGL");
    const bool ok = SDL_GL_SetSwapInterval(on && !background_ ? 1 : 0) == 0;
    return ok || background_;
}

void* Window::gl_proc(const char* name) {
    return SDL_GL_GetProcAddress(name);
}

// ---- Display ----

void Window::set_icon(const std::uint32_t* argb_pixels, int w, int h) {
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(const_cast<std::uint32_t*>(argb_pixels), w, h, 32, w * 4,
                                                              SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return;  // no icon is no reason to stop
    SDL_SetWindowIcon(sdl_window(window_), surface);
    SDL_FreeSurface(surface);
}

void Window::set_title(const std::string& title) {
    SDL_SetWindowTitle(sdl_window(window_), title.c_str());
}

void Window::set_client_size(int w, int h) {
    if (tiled_ || w <= 0 || h <= 0 || mode_ != WindowMode::Windowed) return;
    SDL_Window* win = sdl_window(window_);
    int points_w = 0, points_h = 0;
    SDL_GetWindowSize(win, &points_w, &points_h);
    update_size();
    if (points_w <= 0 || points_h <= 0) return;
    // Pixels per point of the screen the window is on.
    const double fx = double(width_) / points_w, fy = double(height_) / points_h;
    SDL_SetWindowSize(win, int(w / fx + 0.5), int(h / fy + 0.5));
    if (!background_) {
        const int centered = int(SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetWindowDisplayIndex(win)));
        SDL_SetWindowPosition(win, centered, centered);
    }
    update_size();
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
    SDL_Window* win = sdl_window(window_);
    const Rect old = window_bounds(win);
    const int old_w = old.right - old.left, old_h = old.bottom - old.top;
    if (size.automatic() && automatic_bounds_.right <= automatic_bounds_.left) return true;
    update_size();
    if (old_w <= 0 || old_h <= 0 || width_ <= 0 || height_ <= 0) return false;
    const auto flags = SDL_GetWindowFlags(win);
    const int display = SDL_GetWindowDisplayIndex(win);
    SDL_Rect work{};
    if (SDL_GetDisplayUsableBounds(display, &work) != 0) return false;
    int top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetWindowBordersSize(win, &top, &left, &bottom, &right);
    const Rect area{work.x + left, work.y + top, work.x + work.w - right, work.y + work.h - bottom};
    const int available_w = area.right - area.left, available_h = area.bottom - area.top;
    if (available_w <= 0 || available_h <= 0) return false;
    const int w = size.automatic() ? std::min(available_w, automatic_bounds_.right - automatic_bounds_.left)
                                   : int(double(size.width) * old_w / width_ + 0.5);
    const int h = size.automatic() ? std::min(available_h, automatic_bounds_.bottom - automatic_bounds_.top)
                                   : int(double(size.height) * old_h / height_ + 0.5);
    if (w <= 0 || h <= 0 || w > available_w || h > available_h) return false;
    if (flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)) SDL_RestoreWindow(win);
    const int x = std::clamp(old.left, area.left, area.right - w);
    const int y = std::clamp(old.top, area.top, area.bottom - h);
    apply_window_bounds(win, {x, y, x + w, y + h});
    update_size();
    if (!size.automatic() && (width_ != size.width || height_ != size.height)) {
        apply_window_bounds(win, old);
        if (flags & SDL_WINDOW_MAXIMIZED) SDL_MaximizeWindow(win);
        if (flags & SDL_WINDOW_MINIMIZED) SDL_MinimizeWindow(win);
        update_size();
        return false;
    }
    if (size.automatic()) {
        automatic_bounds_ = {};
        fixed_points_ = {};
    } else {
        if (automatic_bounds_.right <= automatic_bounds_.left) {
            automatic_bounds_ =
                (flags & SDL_WINDOW_MAXIMIZED) && placement_.enabled() ? windowed_placement_.bounds : old;
            // Keep the last actual Automatic dimensions when a player resizes through the menu.
            if (window_size_.automatic()) {
                windowed_placement_.bounds = automatic_bounds_;
                windowed_placement_.maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
                placement_.remember(windowed_placement_, mode_);
            }
        }
        fixed_points_ = {w, h};
    }
    return true;
}

bool Window::minimized() const {
    return !hidden_ && (SDL_GetWindowFlags(sdl_window(window_)) & SDL_WINDOW_MINIMIZED) != 0;
}

void Window::set_mode(WindowMode m) {
    if (m == mode_ || tiled_) return;
    release_mouse();
    const bool was_windowed = mode_ == WindowMode::Windowed;
    if (was_windowed) remember_placement();
    mode_ = m;
    armed_ = m != WindowMode::Windowed;
    exclusive_w_ = exclusive_h_ = 0;  // no display mode switch: "exclusive" is borderless at desktop size
    if (hidden_) {
        if (m == WindowMode::Windowed) apply_requested_window_size();
        return;
    }
    SDL_Window* win = sdl_window(window_);
    if (was_windowed) {
        SDL_GetWindowPosition(win, &windowed_x_, &windowed_y_);
        SDL_GetWindowSize(win, &windowed_w_, &windowed_h_);
    }
    SDL_SetWindowFullscreen(win, m == WindowMode::Windowed ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (m == WindowMode::Windowed && placement_.enabled() && windowed_placement_.maximized) {
        if (!(SDL_GetWindowFlags(win) & SDL_WINDOW_MAXIMIZED)) {
            apply_window_bounds(win, windowed_placement_.bounds);
            SDL_MaximizeWindow(win);
        }
    } else if (m == WindowMode::Windowed) {
        // sdl2-compat on macOS goes back to the size the window was created with, not to the last one.
        int w = 0, h = 0;
        SDL_GetWindowSize(win, &w, &h);
        if (placement_.enabled()) {
            apply_window_bounds(win, windowed_placement_.bounds);
        } else if (w != windowed_w_ || h != windowed_h_) {
            apply_window_bounds(win, {windowed_x_, windowed_y_, windowed_x_ + windowed_w_, windowed_y_ + windowed_h_});
        }
    }
    update_size();
    if (m == WindowMode::Windowed) apply_requested_window_size();
}

void Window::update_size() {
    int w = 0, h = 0;
#if SDL_VERSION_ATLEAST(2, 26, 0)
    // Ask the window: after a resize the software renderer still answers with the old size until it draws again, and
    // in background mode it never draws.
    SDL_GetWindowSizeInPixels(sdl_window(window_), &w, &h);
#else
    if (gl_context_)
        SDL_GL_GetDrawableSize(sdl_window(window_), &w, &h);
    else
        SDL_GetRendererOutputSize(sdl_renderer(renderer_), &w, &h);
#endif
    if (w <= 0 || h <= 0 || (w == width_ && h == height_)) return;
    width_ = w, height_ = h;
    resized_ = true;
}

bool Window::take_resized() {
    return std::exchange(resized_, false);
}

bool Window::take_mode_changed() {
    const bool r = mode_changed_;
    mode_changed_ = false;
    return r;
}

bool Window::take_alt_enter() {
    if (alt_enter_presses_ == 0) return false;
    --alt_enter_presses_;
    return true;
}

std::vector<DisplayMode> Window::display_modes(SDL_Window* window) {
    VideoRef video(background_from(nullptr));
    const int display = window ? std::max(0, SDL_GetWindowDisplayIndex(window)) : 0;
    std::vector<DisplayMode> modes;
    for (int i = 0; i < SDL_GetNumDisplayModes(display); ++i) {
        SDL_DisplayMode m = {};
        if (SDL_GetDisplayMode(display, i, &m) == 0) modes.push_back({m.w, m.h, m.refresh_rate});
    }
    const auto rank = [](const DisplayMode& m) { return std::make_tuple(m.width, m.height, m.hz); };
    std::sort(modes.begin(), modes.end(),
              [&](const DisplayMode& a, const DisplayMode& b) { return rank(a) > rank(b); });
    // SDL lists a size once per pixel format.
    modes.erase(std::unique(modes.begin(), modes.end(),
                            [&](const DisplayMode& a, const DisplayMode& b) { return rank(a) == rank(b); }),
                modes.end());
    return modes;
}

// ---- Events, wheel, typed text, presses ----

std::vector<WindowEvent> Window::take_events() {
    return std::exchange(events_, {});
}

void Window::wait(int milliseconds) {
    if (milliseconds <= 0) return;
    if (SDL_WasInit(SDL_INIT_VIDEO))
        SDL_WaitEventTimeout(nullptr, milliseconds);
    else
        SDL_Delay(Uint32(milliseconds));
}

int Window::take_wheel() {
    const int whole = int(wheel_);
    wheel_ -= float(whole);
    return whole;
}

int Window::take_plus_minus() {
    return std::exchange(plus_minus_, 0);
}

void Window::set_text_input(bool on) {
    if (on == text_input_) return;
    text_input_ = on;
    text_.clear();
    if (on)
        SDL_StartTextInput();
    else
        SDL_StopTextInput();
}

std::string Window::take_text() {
    return std::exchange(text_, std::string());
}

// ---- Mouse ----

void Window::set_mouse_confined(bool want) {
    want_clip_ = want && !tiled_;
    update_clip();
}

void Window::mouse_delta(int& dx, int& dy) {
    dx = std::exchange(mouse_dx_, 0);
    dy = std::exchange(mouse_dy_, 0);
    delta_used_ = true;
}

void Window::release_mouse() {
    if (relative_) SDL_SetRelativeMouseMode(SDL_FALSE);
    relative_ = false;
    delta_used_ = false;
    if (clipped_ && window_) SDL_SetWindowMouseGrab(sdl_window(window_), SDL_FALSE);
    clipped_ = false;
    clip_valid_ = false;
}

bool Window::clip_rect(re::Rect& r) const {
    r = clip_rect_;
    return clip_valid_;
}

void Window::update_clip() {
    if (!(want_clip_ && armed_ && active_) || hidden_) {
        release_mouse();
        return;
    }
    update_relative_mouse();
    if (clipped_) return;
    SDL_SetWindowMouseGrab(sdl_window(window_), SDL_TRUE);
    clipped_ = true;
    clip_valid_ = true;
    clip_rect_ = {0, 0, width_, height_};
}

void Window::update_relative_mouse() {
    const bool want = delta_used_ && cursor_hidden_;
    if (want == relative_) return;
    // A system without relative mode keeps the confined pointer, the motion ends at the edge there.
    SDL_SetRelativeMouseMode(want ? SDL_TRUE : SDL_FALSE);
    relative_ = want;
}

}  // namespace re::sdl
