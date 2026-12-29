// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The cases that the window class of every platform passes. W is the window class, F its feeder: a WindowFeeder that is
// made from a W& and hands the window what the system would send. A test file calls each case from an RE_TEST, in
// background mode, so no window is shown.
#pragma once
#include <string>
#include <vector>

#include "re/test.h"
#include "re/vk.h"
#include "re/window_types.h"

namespace re::window_cases {

class WindowFeeder {
public:
    WindowFeeder() = default;
    virtual ~WindowFeeder() = default;
    WindowFeeder(const WindowFeeder&) = delete;
    WindowFeeder& operator=(const WindowFeeder&) = delete;

    virtual void key_down(int vk) = 0;
    virtual void key_repeat(int vk) = 0;  // the system repeats the held key
    virtual void key_up(int vk) = 0;
    // The character the system sends between key_down and key_up. A system without characters for control codes sends
    // nothing for them.
    virtual void text(int code_point) = 0;
    virtual void alt_enter() = 0;  // Enter goes down while Alt is held
    virtual void alt_enter_repeat() = 0;
    virtual void wheel(int notches) = 0;
    virtual void move(int x, int y, int dx, int dy) = 0;  // to x, y in client pixels, dx, dy: relative motion
    virtual void leave() = 0;
    virtual void button(int vk, bool down, int x, int y) = 0;
    virtual void focus(bool gained) = 0;
    virtual void close() = 0;  // the close button
};

using Type = WindowEvent::Type;

inline WindowOptions with_events() {
    WindowOptions options;
    options.events = true;
    return options;
}

// The list as text, for example "down 65, text 97, up 65".
inline std::string to_text(const std::vector<WindowEvent>& events) {
    std::string out;
    for (const WindowEvent& e : events) {
        if (!out.empty()) out += ", ";
        const std::string at = " at " + std::to_string(e.x) + " " + std::to_string(e.y);
        switch (e.type) {
            case Type::KeyDown:
                out += (e.repeat ? "repeat " : "down ") + std::to_string(e.key);
                break;
            case Type::KeyUp:
                out += "up " + std::to_string(e.key);
                break;
            case Type::Text:
                out += "text " + std::to_string(e.value);
                break;
            case Type::MouseMove:
                out += "move" + at;
                break;
            case Type::MouseLeave:
                out += "leave";
                break;
            case Type::ButtonDown:
                out += "press " + std::to_string(e.key) + at;
                break;
            case Type::ButtonUp:
                out += "release " + std::to_string(e.key) + at;
                break;
            case Type::Wheel:
                out += "wheel " + std::to_string(e.value) + at;
                break;
            case Type::FocusGained:
                out += "focus";
                break;
            case Type::FocusLost:
                out += "blur";
                break;
        }
    }
    return out;
}

template <class W>
void check_events(W& window, const std::string& expected, const std::string& what) {
    const std::string got = to_text(window.take_events());
    re::test::check(got == expected, what + " (" + got + ")");
}

template <class W, class F>
void keys_and_text() {
    W w("anvil test", 320, 240, with_events());
    F feed(w);
    w.take_events();
    feed.key_down('A');
    feed.text('a');
    feed.key_up('A');
    check_events(w, "down 65, up 65", "text input is off when a window starts");

    w.set_text_input(true);
    feed.key_down('A');
    feed.text('a');
    feed.key_repeat('A');
    feed.text('a');
    feed.key_up('A');
    check_events(w, "down 65, text 97, repeat 65, text 97, up 65", "text stands between down and up");
    check_events(w, "", "events are given once");
    re::test::check(w.take_text() == "aa", "take_text() has the same characters");

    feed.text(0xE4);
    feed.text(0x20AC);
    check_events(w, "text 228, text 8364", "one code point per event");
    re::test::check(w.take_text() == "\xC3\xA4\xE2\x82\xAC", "take_text() is UTF-8");

    w.set_text_input(false);
    feed.text('a');
    check_events(w, "", "no text after set_text_input(false)");
}

template <class W, class F>
void control_codes() {
    W w("anvil test", 320, 240, with_events());
    F feed(w);
    w.set_escape_closes(false);
    w.set_text_input(true);
    w.take_events();
    for (const int code : {8, 13, 27}) {  // Backspace, Enter, Esc: the virtual key has the value of the character
        const std::string number = std::to_string(code);
        feed.key_down(code);
        feed.text(code);
        feed.key_up(code);
        check_events(w, "down " + number + ", text " + number + ", up " + number, "control code " + number);
    }
    re::test::check(w.take_text().empty(), "take_text() drops control codes");
}

template <class W, class F>
void modifiers() {
    W w("anvil test", 320, 240, with_events());
    F feed(w);
    w.take_events();
    feed.key_down(kVkShift);
    feed.key_down('A');
    feed.key_up(kVkShift);
    feed.key_down(kVkControl);
    feed.key_down('B');
    feed.key_up(kVkControl);
    feed.key_down('C');
    std::string got;
    for (const WindowEvent& e : w.take_events())
        if (e.type == Type::KeyDown && e.key >= 'A') {
            got += char(e.key);
            if (e.shift) got += '+';
            if (e.ctrl) got += '^';
        }
    re::test::check(got == "A+B^C", "shift and ctrl as held at the time of the event (" + got + ")");
}

template <class W, class F>
void mouse() {
    W w("anvil test", 320, 240, with_events());
    F feed(w);
    w.take_events();
    feed.move(10, 20, 3, -4);
    feed.move(12, 21, 2, 1);
    feed.button(kVkMButton, true, 12, 21);
    re::test::check(w.mouse_middle() && !w.mouse_left() && !w.mouse_right(), "the middle button is held");
    feed.wheel(-2);
    feed.button(kVkMButton, false, 13, 22);
    re::test::check(!w.mouse_middle(), "the middle button is free");
    feed.button(kVkLButton, true, 13, 22);
    feed.button(kVkLButton, false, 13, 22);
    feed.button(kVkRButton, true, 13, 22);
    feed.button(kVkRButton, false, 13, 22);
    feed.leave();
    const std::string wheel = "wheel " + std::to_string(-2 * kWheelNotch) + " at 12 21";
    check_events(w,
                 "move at 10 20, move at 12 21, press 4 at 12 21, " + wheel +
                     ", release 4 at 13 22, press 1 at 13 22, release 1 at 13 22, press 2 at 13 22, "
                     "release 2 at 13 22, leave",
                 "mouse events in order, in client pixels");
    re::test::check(w.take_wheel() == -2 * kWheelNotch, "take_wheel() counts as well");
}

template <class W, class F>
void relative_motion() {
    W w("anvil test", 320, 240);
    F feed(w);
    int dx = -1, dy = -1;
    w.mouse_delta(dx, dy);
    re::test::check(dx == 0 && dy == 0, "no motion yet");
    feed.move(10, 20, 3, -4);
    feed.move(12, 21, 2, 1);
    w.mouse_delta(dx, dy);
    re::test::check(dx == 5 && dy == -3, "motion adds up");
    w.mouse_delta(dx, dy);
    re::test::check(dx == 0 && dy == 0, "motion is given once");
    feed.move(14, 25, 2, 4);
    feed.focus(false);
    w.mouse_delta(dx, dy);
    re::test::check(dx == 0 && dy == 0, "motion from before the focus was lost is dropped");
}

template <class W, class F>
void focus_lost() {
    W w("anvil test", 320, 240, with_events());
    F feed(w);
    feed.focus(true);
    w.take_events();
    feed.key_down('W');
    feed.button(kVkLButton, true, 5, 6);
    re::test::check(w.key_down('W') && w.mouse_left(), "key and button are held");
    feed.focus(false);
    re::test::check(!w.key_down('W') && !w.mouse_left(), "losing the focus releases keys and buttons");
    feed.key_up('W');
    feed.button(kVkLButton, false, 5, 6);
    feed.focus(true);
    check_events(w, "down 87, press 1 at 5 6, blur, focus", "FocusLost stands for every release");
}

template <class W, class F>
void events_off() {
    W w("anvil test", 320, 240);
    F feed(w);
    w.set_text_input(true);
    feed.key_down('A');
    feed.text('a');
    feed.move(1, 2, 1, 2);
    feed.wheel(1);
    feed.focus(false);
    re::test::check(w.take_events().empty(), "no events without WindowOptions::events");
    re::test::check(w.take_text() == "a" && w.take_wheel() == kWheelNotch, "the counters work without it");
}

template <class W, class F>
void alt_enter() {
    WindowOptions options = with_events();
    options.alt_enter_switches = false;
    W w("anvil test", 320, 240, options);
    F feed(w);
    w.take_events();
    re::test::check(!w.take_alt_enter(), "not pressed yet");
    feed.alt_enter();
    feed.alt_enter_repeat();
    feed.key_up(kVkReturn);
    re::test::check(w.take_alt_enter() && !w.take_alt_enter(), "reported once per press, not for the key repeat");
    re::test::check(w.mode() == WindowMode::Windowed && !w.take_mode_changed(), "the mode does not change");
    std::string enter;
    for (const WindowEvent& e : w.take_events())
        if (e.key == kVkReturn || e.type == Type::Text) enter += to_text({e}) + " ";
    re::test::check(enter.empty(), "the game does not see Enter (" + enter + ")");

    W switching("anvil test", 320, 240, WindowOptions{});
    F feed_switching(switching);
    feed_switching.alt_enter();
    re::test::check(switching.mode() == WindowMode::Borderless && switching.take_mode_changed(),
                    "by default the window switches");
    re::test::check(!switching.take_alt_enter(), "then the key is not reported");
}

template <class W, class F>
void close_query() {
    W w("anvil test", 320, 240, WindowOptions{});
    F feed(w);
    int asked = 0;
    bool answer = false;
    w.set_close_query([&] {
        ++asked;
        return answer;
    });
    re::test::check(w.pump_messages() && asked == 0, "nobody asks without a request");
    feed.close();
    re::test::check(w.pump_messages() && asked == 1, "false: open, asked " + std::to_string(asked) + " times");
    re::test::check(w.pump_messages() && asked == 1, "the request is gone");
    answer = true;
    feed.close();
    re::test::check(!w.pump_messages() && asked == 2, "true: the window closes");
    re::test::check(!w.pump_messages() && asked == 2, "it stays closed");
}

template <class W, class F>
void display_modes() {
    W w("anvil test", 320, 240, WindowOptions{});
    const std::vector<DisplayMode> modes = W::display_modes();
    re::test::check(!modes.empty(), "the primary monitor has modes");
    for (size_t i = 0; i < modes.size(); ++i) {
        const DisplayMode& m = modes[i];
        re::test::check(m.width > 0 && m.height > 0 && m.hz >= 0, "a mode has a size");
        if (i == 0) continue;
        const DisplayMode& p = modes[i - 1];
        const bool smaller = m.width != p.width     ? m.width < p.width
                             : m.height != p.height ? m.height < p.height
                                                    : m.hz < p.hz;
        re::test::check(smaller, "largest first, no duplicates");
    }
}

}  // namespace re::window_cases
