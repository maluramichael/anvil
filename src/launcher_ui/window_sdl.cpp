// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The launcher window on Linux and macOS: anvil::sdl::Window shows the picture, events come through its hook.
#include <SDL.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "re/key_names.h"
#include "re/launcher/box_view.h"
#include "re/launcher/system.h"
#include "re/log.h"
#include "re/sdl/keymap.h"
#include "re/sdl/window.h"

namespace re::launcher::ui {
namespace {

struct State {
    BoxView& view;
    re::sdl::Window& window;
    float per_point = 1;  // pixels per point of the screen
    bool quit = false;
    Uint32 last_tick = 0;
    std::vector<SDL_GameController*> pads{};
    int stick_x = 0, stick_y = 0;
    bool slow = false;
};

std::string key_name_of(SDL_Keycode k) {
    // Punctuation is written as the character of the keyboard layout, not as the US one of re::key_name.
    const bool letter_or_digit = (k >= SDLK_a && k <= SDLK_z) || (k >= SDLK_0 && k <= SDLK_9);
    if (k > 32 && k < 127 && !letter_or_digit) return std::string(1, static_cast<char>(k));
    const char* own = re::key_name(re::sdl::vk_from_key(k));
    if (*own) return own;
    const char* name = SDL_GetKeyName(k);
    return name ? name : "";
}

const struct {
    SDL_Keycode sym;
    Key key;
} kKeyCommands[] = {
    {SDLK_UP, Key::Up},          {SDLK_DOWN, Key::Down},     {SDLK_LEFT, Key::Left},     {SDLK_RIGHT, Key::Right},
    {SDLK_SPACE, Key::Space},    {SDLK_ESCAPE, Key::Escape}, {SDLK_PAGEUP, Key::PageUp}, {SDLK_PAGEDOWN, Key::PageDown},
    {SDLK_BACKSPACE, Key::Back}, {SDLK_DELETE, Key::Delete}, {SDLK_HOME, Key::Home},     {SDLK_END, Key::End},
    {SDLK_TAB, Key::Tab},
};

Key command_of(SDL_Keycode sym, bool ctrl) {
    for (const auto& c : kKeyCommands)
        if (c.sym == sym) return c.key;
    if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) return ctrl ? Key::Play : Key::Enter;
    if (ctrl && sym == SDLK_f) return Key::Search;
    if (ctrl && sym == SDLK_v) return Key::Paste;
    return Key::Other;
}

void key_down(State& s, const SDL_Keysym& sym) {
    KeyInput k;
    k.name = key_name_of(sym.sym);
    k.shift = (sym.mod & KMOD_SHIFT) != 0;
    k.ctrl = (sym.mod & (KMOD_CTRL | KMOD_GUI)) != 0;
    k.key = command_of(sym.sym, k.ctrl);
    s.view.key(k);
}

void pad_key(State& s, Key key) {
    KeyInput k;
    k.key = key;
    k.pad = true;
    s.view.key(k);
}

void pad_button(State& s, Uint8 button) {
    static const struct {
        int button;
        Key key;
    } kButtons[] = {
        {SDL_CONTROLLER_BUTTON_DPAD_UP, Key::Up},
        {SDL_CONTROLLER_BUTTON_DPAD_DOWN, Key::Down},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, Key::Left},
        {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, Key::Right},
        {SDL_CONTROLLER_BUTTON_A, Key::Enter},
        {SDL_CONTROLLER_BUTTON_B, Key::Escape},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, Key::PageUp},
        {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, Key::PageDown},
        {SDL_CONTROLLER_BUTTON_START, Key::Play},
    };
    for (const auto& b : kButtons)
        if (b.button == button) pad_key(s, b.key);
}

// The left stick moves like the pad, once per push over the dead zone.
void pad_stick(State& s, const SDL_ControllerAxisEvent& axis) {
    if (axis.axis != SDL_CONTROLLER_AXIS_LEFTX && axis.axis != SDL_CONTROLLER_AXIS_LEFTY) return;
    const bool vertical = axis.axis == SDL_CONTROLLER_AXIS_LEFTY;
    const int way = axis.value > 20000 ? 1 : axis.value < -20000 ? -1 : 0;
    int& held = vertical ? s.stick_y : s.stick_x;
    if (way && way != held) pad_key(s, vertical ? (way > 0 ? Key::Down : Key::Up) : (way > 0 ? Key::Right : Key::Left));
    held = way;
}

void mouse_button(State& s, const SDL_MouseButtonEvent& b) {
    const float f = s.per_point;
    if (b.button == SDL_BUTTON_LEFT) {
        s.view.pointer(b.type == SDL_MOUSEBUTTONDOWN ? Pointer::Down : Pointer::Up, b.x * f, b.y * f);
    } else if (b.type == SDL_MOUSEBUTTONDOWN && (b.button == SDL_BUTTON_RIGHT || b.button == SDL_BUTTON_MIDDLE)) {
        KeyInput button;  // only a waiting key binding takes these
        button.name = b.button == SDL_BUTTON_RIGHT ? "MouseRight" : "MouseMiddle";
        button.mouse = true;
        s.view.key(button);
    }
}

bool event(State& s, const SDL_Event& e) {
    const float f = s.per_point;
    switch (e.type) {
        case SDL_QUIT:
            s.view.request_close();
            return true;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_CLOSE) {
                s.view.request_close();
                return true;
            }
            if (e.window.event == SDL_WINDOWEVENT_LEAVE) s.view.pointer(Pointer::Leave, -1, -1);
            return false;  // the window keeps its size up to date
        case SDL_KEYDOWN:
            key_down(s, e.key.keysym);
            return true;
        case SDL_TEXTINPUT:
            s.view.text(e.text.text);
            return true;
        case SDL_MOUSEMOTION:
            s.view.pointer(Pointer::Move, e.motion.x * f, e.motion.y * f);
            return true;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            mouse_button(s, e.button);
            return true;
        case SDL_MOUSEWHEEL: {
            int x = 0, y = 0;
            SDL_GetMouseState(&x, &y);
            const float notches = float(e.wheel.y) * (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1);
            s.view.wheel(x * f, y * f, notches);
            return true;
        }
        case SDL_CONTROLLERDEVICEADDED:
            if (SDL_GameController* pad = SDL_GameControllerOpen(e.cdevice.which)) s.pads.push_back(pad);
            return true;
        case SDL_CONTROLLERBUTTONDOWN:
            pad_button(s, e.cbutton.button);
            return true;
        case SDL_CONTROLLERAXISMOTION:
            pad_stick(s, e.caxis);
            return true;
        default:
            return false;
    }
}

bool pump(State& s) {
    if (!s.window.pump_messages()) s.quit = true;
    s.window.take_resized();
    int points_w = 0, points_h = 0;
    SDL_GetWindowSize(static_cast<SDL_Window*>(s.window.native_handle()), &points_w, &points_h);
    const int w = s.window.width(), h = s.window.height();
    s.per_point = points_w > 0 ? float(w) / float(points_w) : 1;
    if (w != s.view.render().width() || h != s.view.render().height()) s.view.resize(w, h, s.per_point);
    const Uint32 now = SDL_GetTicks();
    s.view.tick((now - s.last_tick) / 1000.0);
    s.last_tick = now;
    // Present every round: after a resize or an expose the old picture is gone, and it is cheap.
    const Canvas& c = s.view.render();
    s.window.present(c.data(), c.width(), c.height());
    if (!s.slow && SDL_GetTicks() - now > 80) s.slow = true, s.view.set_motion(false);
    SDL_Delay(12);
    return !s.quit;
}

// The system's own dialog through the program that has one.
std::string pick_path(PathKind kind, const std::string& title, const std::string& start) {
    Run r;
    r.capture = true;
    std::string safe;
    for (const char c : title)
        if (c != '"' && c != '\\') safe += c;
#ifdef __APPLE__
    (void)start;
    const char* what = kind == PathKind::Folder     ? "choose folder"
                       : kind == PathKind::OpenFile ? "choose file"
                                                    : "choose file name";
    r.exe = "/usr/bin/osascript";
    r.args = {"-e", "POSIX path of (" + std::string(what) + " with prompt \"" + safe + "\")"};
    RunResult result = run(r);
#else
    r.exe = "/usr/bin/zenity";
    r.args = {"--file-selection", "--title=" + safe, "--filename=" + start};
    if (kind == PathKind::Folder) r.args.push_back("--directory");
    if (kind == PathKind::SaveFile) r.args.push_back("--save");
    RunResult result = run(r);
    if (!result.started) {
        r.exe = "/usr/bin/kdialog";
        r.args = {kind == PathKind::Folder     ? "--getexistingdirectory"
                  : kind == PathKind::OpenFile ? "--getopenfilename"
                                               : "--getsavefilename",
                  start};
        result = run(r);
    }
#endif
    return result.started && result.exit_code == 0 ? trim(result.output) : std::string();
}

// A size from a larger screen is made smaller, so that Play stays on this one.
void fit_screen(SDL_Window* window) {
    SDL_Rect usable = {};
    if (SDL_GetDisplayUsableBounds(std::max(0, SDL_GetWindowDisplayIndex(window)), &usable) != 0) return;
    constexpr int kTitleBar = 40;  // in points, roughly: not every system reports the frame
    int w = 0, h = 0;
    SDL_GetWindowSize(window, &w, &h);
    if (w <= usable.w && h <= usable.h - kTitleBar) return;
    SDL_SetWindowSize(window, std::min(w, usable.w), std::min(h, usable.h - kTitleBar));
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

}  // namespace

int run_window(Launcher& launcher, BoxView& view, WindowSize& size) {
    if (launcher.background()) set_env("ANVIL_BACKGROUND", "1");
    std::unique_ptr<re::sdl::Window> window;
    try {
        window = std::make_unique<re::sdl::Window>(launcher.info.title, size.width > 0 ? size.width : 1180,
                                                   size.height > 0 ? size.height : 740);
    } catch (const std::exception& e) {
        re::log_line("%s: %s", launcher.info.id.c_str(), e.what());
        return 1;
    }
    State s{view, *window};
    window->set_escape_closes(false);
    window->set_presentation(false, false);
    window->set_event_hook([&s](const void* e) { return event(s, *static_cast<const SDL_Event*>(e)); });
    auto* handle = static_cast<SDL_Window*>(window->native_handle());
    SDL_SetWindowMinimumSize(handle, 640, 480);
    fit_screen(handle);
    int opened_w = 0, opened_h = 0;
    SDL_GetWindowSize(handle, &opened_w, &opened_h);
    if (size.maximized) SDL_MaximizeWindow(handle);
    const Picture& icon = view.theme().icon;
    if (!icon.empty()) window->set_icon(icon.argb.data(), icon.width, icon.height);
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    SDL_StartTextInput();
    view.set_motion(!launcher.background());

    Host host;
    host.pick = [](PathKind kind, const std::string& title, const std::string&, const std::string& start) {
        return pick_path(kind, title, start);
    };
    host.clipboard = [] {
        char* text = SDL_GetClipboardText();
        const std::string out = text ? text : "";
        SDL_free(text);
        return out;
    };
    host.pump = [&s] { return pump(s); };
    view.set_host(std::move(host));

    s.last_tick = SDL_GetTicks();
    const Uint32 started = s.last_tick;
    const int quit_after = launcher.switches().quit_after;
    while (pump(s) && !view.closing())
        if (quit_after > 0 && SDL_GetTicks() - started >= static_cast<Uint32>(quit_after) * 1000) break;

    view.set_host(Host{});
    // SDL does not tell the size behind a maximized window: the stored one stays then. A window nobody touched keeps it
    // too, also when the screen was too small for it.
    const Uint32 flags = SDL_GetWindowFlags(handle);
    size.maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    int points_w = 0, points_h = 0;
    SDL_GetWindowSize(handle, &points_w, &points_h);
    if (!(flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) && (points_w != opened_w || points_h != opened_h))
        size.width = points_w, size.height = points_h;
    for (SDL_GameController* pad : s.pads) SDL_GameControllerClose(pad);
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    return 0;
}

}  // namespace re::launcher::ui
