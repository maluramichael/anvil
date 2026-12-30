// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The view of the launcher: a title picture from edge to edge on the left, on a page of settings only the spine of the
// game's case. It draws the model of re::launcher::Launcher; a game sets a theme and hooks and draws nothing by
// itself, unless it adds a control of its own (CustomControl). See docs/launcher.md.
//
//   re::launcher::ui::BoxView view(my_theme());
//   MyLauncher launcher(my_info(), view);
//   return re::launcher::ui::run(launcher, view, argc, argv);
//
// The view draws into its own ARGB image and knows no window: window_win32.cpp (Windows, XP and up) and
// window_sdl.cpp (Linux, macOS) feed it with events and show the image, tests do the same without a window.
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "re/launcher/canvas.h"
#include "re/launcher/launcher.h"
#include "re/launcher/theme.h"

namespace re::launcher::ui {

// Commands of keyboard and controller. Play is Ctrl+Enter and Start, Search is Ctrl+F, Back is Backspace.
enum class Key {
    Up,
    Down,
    Left,
    Right,
    Enter,
    Space,
    Escape,
    PageUp,
    PageDown,
    Back,
    Delete,
    Home,
    End,
    Tab,
    Play,
    Search,
    Paste,
    Other,
};

struct KeyInput {
    Key key = Key::Other;
    std::string name;  // for key bindings: "A", "7", "F5", "Space", "Left", "Ctrl", "Num 1", "," ...
    bool shift = false;
    bool ctrl = false;   // for Control::chords (AltGr is not Ctrl)
    bool pad = false;    // from a controller
    bool mouse = false;  // a mouse button ("MouseRight"): only a waiting key binding with Control::mouse takes it
    int code = 0;        // Windows virtual key, for engines that store codes; 0 elsewhere (SDL, mouse, controller)
};

enum class Pointer { Move, Down, Up, Leave };

// ---- a control of the game's own ----

struct Painter {
    Canvas& canvas;
    const Theme& theme;
    bool compact;  // window up to 820 wide
};

struct ControlState {
    bool hover = false, focus = false, pressed = false, disabled = false;
};

// Drawn in place of the control with the same id, inside its row. Use the colours of the theme, the type of the design
// and the states of ControlState. A returned value is set on the control.
class CustomControl {
public:
    virtual ~CustomControl() = default;
    virtual float height(Painter& painter, float width) = 0;
    virtual void draw(Painter& painter, const Rect& area, const Control& control, const ControlState& state) = 0;
    virtual std::optional<std::string> key(const Control&, Key) { return std::nullopt; }  // Left, Right, Enter, Space
    virtual std::optional<std::string> click(const Control&, Point /*at*/, const Rect& /*area*/) {
        return std::nullopt;
    }
};

// ---- the view ----

// What only the window can do. All empty in tests and unattended runs.
struct Host {
    std::function<std::string(PathKind, const std::string& title, const std::string& filter, const std::string& start)>
        pick;
    std::function<std::string()> clipboard;
    // Waits for events, feeds them to the view and shows it; false when the window is gone. Needed for questions.
    std::function<bool()> pump;
};

class BoxView : public View {
public:
    explicit BoxView(Theme theme);
    ~BoxView() override;
    BoxView(const BoxView&) = delete;
    BoxView& operator=(const BoxView&) = delete;

    void attach(Launcher& launcher);  // also turns on the watch over a started game (Launcher::start_watch_ms)
    Theme& theme();                   // a colour may follow a setting: change it in Launcher::changed
    void add_custom(const std::string& control_id, std::shared_ptr<CustomControl> control);

    // ---- the window's side ----
    void set_host(Host host);
    // Size of the image in real pixels and pixels per unit of the design (1 at 96 dpi).
    void resize(int width, int height, float scale);
    const Canvas& render();
    bool dirty() const;                            // render() would give another picture
    void tick(double seconds);                     // motion, messages, the running job
    void set_motion(bool on);                      // off in unattended runs and when the system asks for less motion
    void pointer(Pointer type, float x, float y);  // real pixels, left button
    void wheel(float x, float y, float notches);   // notches: positive away from the user
    void key(const KeyInput& input);
    void text(const std::string& utf8);  // typed characters
    void request_close();                // close button of the window
    bool closing() const;

    // ---- inspection (tests) ----
    std::string focused() const;  // "play", "page:sound", "c:volume", "mod:1", "dlg:0" ...
    bool focus(const std::string& item);
    std::vector<std::string> items() const;                       // what can take the focus now
    std::optional<Rect> item_box(const std::string& item) const;  // in real pixels
    std::optional<Rect> notice_box() const;                       // the message on the screen, in real pixels

    // ---- View ----
    void refresh() override;
    void show(const std::string& page, const std::string& control) override;
    void message(Severity severity, const std::string& text) override;
    int ask(const std::string& question, const std::vector<std::string>& answers, int fallback) override;
    std::string pick(PathKind kind, const std::string& title, const std::string& filter,
                     const std::string& start) override;
    bool screenshot(const std::string& file) override;
    void close() override;
    void offer(Severity severity, const std::string& text, const std::string& action,
               const std::function<void()>& act) override;

protected:
    // The name a pressed key is stored under. Override if the engine spells keys differently.
    virtual std::string key_name(const KeyInput& input) const { return input.name; }

public:
    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

// Starts the launcher, runs its test switches and, unless they end it, shows the window until it is closed.
// Besides the switches of the core: -size WxH (units of the design) and -scale N (pixels per unit).
int run(Launcher& launcher, BoxView& view, std::vector<std::string> args);
int run(Launcher& launcher, BoxView& view, int argc, char** argv);

// The size the person gave the window, in units of the design; 0 is the normal size. run() keeps it in the file
// launcher-window.ini of the user folder (user_dir), so that the next start opens the same window. Unattended runs and
// runs with -size neither read nor write it.
struct WindowSize {
    int width = 0, height = 0;
    bool maximized = false;  // width and height are then the size the window goes back to
};
WindowSize load_window_size(const std::string& file);  // the normal size if there is no usable one
bool save_window_size(const std::string& file, const WindowSize& size);

// The window of the platform (window_win32.cpp or window_sdl.cpp): 0 after a normal end. It opens with `size` and
// leaves there what the person made of it.
int run_window(Launcher& launcher, BoxView& view, WindowSize& size);

}  // namespace re::launcher::ui
