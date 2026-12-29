// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Window and image output on SDL2: the image lives in a streaming texture, centered with the factor from
// re/viewport.h (nearest), borders black or blurred. Alt+Enter (Option+Enter, Cmd+Enter) switches between window and
// full screen. All sizes are real pixels: on high-DPI screens the window is half as large in points, so "enlarge by
// whole factors" stays whole. With GlConfig the window has an OpenGL context instead of the renderer and the texture.
#include "re/sdl/window.h"

#include <SDL.h>

#include <cstdio>
#include <stdexcept>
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

Window::Window(const std::string& title, int client_w, int client_h, const re::Rect* tile, bool background,
               const GlConfig* gl)
    : background_(background) {
    init_video(background_);
    tiled_ = tile != nullptr;
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (background_) flags |= SDL_WINDOW_HIDDEN;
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
    // SDL2 switches text input on with the video system, so macOS treats the window as a text field and shows the accent
    // popup when a key is held. Off until set_text_input(true), as text_input_ says.
    SDL_StopTextInput();
    width_ = client_w, height_ = client_h;
    src_w_ = client_w, src_h_ = client_h;
    planned_rect_ = {x, y, x + w, y + h};
    active_ = !background_;
}

// The public constructors delegate: when they throw, the destructor cleans up.
Window::Window(const std::string& title, int client_w, int client_h, const re::Rect* tile, const char* background_env)
    : Window(title, client_w, client_h, tile, background_from(background_env), nullptr) {
    SDL_Window* win = sdl_window(window_);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");  // nearest
    renderer_ = SDL_CreateRenderer(win, -1, background_ ? SDL_RENDERER_SOFTWARE : SDL_RENDERER_ACCELERATED);
    if (!renderer_) renderer_ = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer_) throw std::runtime_error(std::string("Could not create the renderer: ") + SDL_GetError());
    update_size();
    resized_ = false;  // the first size is no change
}

Window::Window(const std::string& title, int client_w, int client_h, const GlConfig& gl, const re::Rect* tile,
               const char* background_env)
    : Window(title, client_w, client_h, tile, gl.background || background_from(background_env), &gl) {
    gl_context_ = SDL_GL_CreateContext(sdl_window(window_));
    if (!gl_context_) throw std::runtime_error(std::string("Could not create the OpenGL context: ") + SDL_GetError());
    make_current();
    set_vsync(gl.vsync);
    update_size();
    resized_ = false;  // the first size is no change
}

Window::~Window() {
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
    // Hide the pointer when the game draws its own.
    const bool shown = SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE;
    if (shown == cursor_hidden_) SDL_ShowCursor(cursor_hidden_ ? SDL_DISABLE : SDL_ENABLE);
    update_clip();
    return !closed_;
}

void Window::handle_event(const void* ev) {
    if (event_hook_ && event_hook_(ev)) return;
    const SDL_Event& e = *static_cast<const SDL_Event*>(ev);
    auto pixel_x = [&](int px) {
        int ww = 0, wh = 0;
        SDL_GetWindowSize(sdl_window(window_), &ww, &wh);
        return ww > 0 ? int(double(px) * width_ / ww) : px;
    };
    auto pixel_y = [&](int py) {
        int ww = 0, wh = 0;
        SDL_GetWindowSize(sdl_window(window_), &ww, &wh);
        return wh > 0 ? int(double(py) * height_ / wh) : py;
    };
    switch (e.type) {
        case SDL_QUIT:
            closed_ = true;
            break;
        case SDL_WINDOWEVENT:
            switch (e.window.event) {
                case SDL_WINDOWEVENT_CLOSE:
                    closed_ = true;
                    break;
                case SDL_WINDOWEVENT_SIZE_CHANGED:
                case SDL_WINDOWEVENT_RESIZED:
                    update_size();
                    break;
                case SDL_WINDOWEVENT_FOCUS_GAINED:
                    active_ = true;
                    break;
                case SDL_WINDOWEVENT_FOCUS_LOST:
                case SDL_WINDOWEVENT_MINIMIZED:
                    active_ = false;
                    for (bool& k : keys_) k = false;
                    mouse_left_ = mouse_right_ = false;
                    release_mouse();
                    armed_ = false;
                    break;
                default:
                    break;
            }
            break;
        case SDL_KEYDOWN: {
            const SDL_Keycode key = e.key.keysym.sym;
            // Alt+Enter (Option) and Cmd+Enter switch between window and full screen without the game seeing Enter.
            if ((key == SDLK_RETURN || key == SDLK_KP_ENTER) && (e.key.keysym.mod & (KMOD_ALT | KMOD_GUI))) {
                if (!e.key.repeat && !tiled_) {
                    set_mode(mode_ == WindowMode::Windowed ? fullscreen_kind_ : WindowMode::Windowed);
                    mode_changed_ = true;
                }
                break;
            }
            const int vk = vk_from_key(key);
            if (vk) keys_[vk & 0xff] = true;
            if (!e.key.repeat) {
                if (vk == kVkOemPlus || vk == kVkAdd) ++plus_minus_;
                if (vk == kVkOemMinus || vk == kVkSubtract) --plus_minus_;
            }
            if (vk == kVkEscape && escape_closes_) closed_ = true;
            break;
        }
        case SDL_KEYUP: {
            const int vk = vk_from_key(e.key.keysym.sym);
            if (vk) keys_[vk & 0xff] = false;
            break;
        }
        case SDL_TEXTINPUT: {
            const std::string typed = e.text.text;
            if (text_input_ && text_.size() + typed.size() <= kMaxText) text_ += typed;
            break;
        }
        case SDL_MOUSEWHEEL: {
#if SDL_VERSION_ATLEAST(2, 0, 18)
            const float notches = e.wheel.preciseY;
#else
            const float notches = float(e.wheel.y);
#endif
            wheel_ += (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -notches : notches) * float(kWheelNotch);
            break;
        }
        case SDL_MOUSEMOTION:
            mouse_x_ = pixel_x(e.motion.x);
            mouse_y_ = pixel_y(e.motion.y);
            mouse_seen_ = true;
            break;
        case SDL_MOUSEBUTTONDOWN:
            mouse_x_ = pixel_x(e.button.x), mouse_y_ = pixel_y(e.button.y), mouse_seen_ = true;
            if (e.button.button == SDL_BUTTON_LEFT) mouse_left_ = true;
            if (e.button.button == SDL_BUTTON_RIGHT) mouse_right_ = true;
            armed_ = true;  // window mode: only a click into the image captures the mouse
            break;
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT) mouse_left_ = false;
            if (e.button.button == SDL_BUTTON_RIGHT) mouse_right_ = false;
            break;
        default:
            break;
    }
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
    const re::ViewRect r = re::fit_view(w, h, width_, height_, integer_);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    const bool borders = r.x > 0 || r.y > 0 || r.x + r.w < width_ || r.y + r.h < height_;
    if (borders && blur_) {
        // The border image is computed at a quarter of the resolution and stretched: it is blurred anyway.
        const int bw = (width_ + 3) / 4, bh = (height_ + 3) / 4;
        re::make_backdrop(argb_pixels, w, h, bw, bh, backdrop_);
        if (!backdrop_tex_ || backdrop_w_ != bw || backdrop_h_ != bh) {
            if (backdrop_tex_) SDL_DestroyTexture(sdl_texture(backdrop_tex_));
            backdrop_tex_ = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, bw, bh);
            if (backdrop_tex_) SDL_SetTextureScaleMode(sdl_texture(backdrop_tex_), SDL_ScaleModeLinear);
            backdrop_w_ = bw, backdrop_h_ = bh;
        }
        if (backdrop_tex_) {
            SDL_UpdateTexture(sdl_texture(backdrop_tex_), nullptr, backdrop_.data(), bw * 4);
            SDL_RenderCopy(ren, sdl_texture(backdrop_tex_), nullptr, nullptr);
        }
    }
    const SDL_Rect dst = {r.x, r.y, r.w, r.h};
    SDL_RenderCopy(ren, sdl_texture(texture_), nullptr, &dst);
    if (overlay_) draw_overlay();
    SDL_RenderPresent(ren);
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
    const re::ViewRect r = re::fit_view(src_w, src_h, width_, height_, integer_);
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

bool Window::minimized() const {
    return !background_ && (SDL_GetWindowFlags(sdl_window(window_)) & SDL_WINDOW_MINIMIZED) != 0;
}

void Window::set_mode(WindowMode m) {
    if (m == mode_) return;
    release_mouse();
    const bool was_windowed = mode_ == WindowMode::Windowed;
    mode_ = m;
    armed_ = m != WindowMode::Windowed;
    exclusive_w_ = exclusive_h_ = 0;  // no display mode switch: "exclusive" is borderless at desktop size
    if (background_) return;          // only record it
    SDL_Window* win = sdl_window(window_);
    if (was_windowed) {
        SDL_GetWindowPosition(win, &windowed_x_, &windowed_y_);
        SDL_GetWindowSize(win, &windowed_w_, &windowed_h_);
    }
    SDL_SetWindowFullscreen(win, m == WindowMode::Windowed ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (m == WindowMode::Windowed) {
        // sdl2-compat on macOS goes back to the size the window was created with, not to the last one.
        int w = 0, h = 0;
        SDL_GetWindowSize(win, &w, &h);
        if (w != windowed_w_ || h != windowed_h_) {
            SDL_SetWindowSize(win, windowed_w_, windowed_h_);
            SDL_SetWindowPosition(win, windowed_x_, windowed_y_);
        }
    }
    update_size();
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

// ---- Wheel, typed text, presses ----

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

void Window::release_mouse() {
    if (clipped_ && window_) SDL_SetWindowMouseGrab(sdl_window(window_), SDL_FALSE);
    clipped_ = false;
    clip_valid_ = false;
}

bool Window::clip_rect(re::Rect& r) const {
    r = clip_rect_;
    return clip_valid_;
}

void Window::update_clip() {
    if (!(want_clip_ && armed_ && active_) || background_) {
        release_mouse();
        return;
    }
    if (clipped_) return;
    SDL_SetWindowMouseGrab(sdl_window(window_), SDL_TRUE);
    clipped_ = true;
    clip_valid_ = true;
    clip_rect_ = {0, 0, width_, height_};
}

}  // namespace re::sdl
