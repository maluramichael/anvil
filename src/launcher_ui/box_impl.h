// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// State of BoxView, shared by box_view.cpp (events, navigation, jobs) and box_draw.cpp (layout and drawing).
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

#include "re/launcher/box_view.h"

namespace re::launcher::ui {

// Fixed colours of the design.
constexpr Color kInk = rgb(0x1C1D22);
constexpr Color kPaper = rgb(0xFFFFFF);
constexpr Color kRed = rgb(0xC4161C);
constexpr Color kBlue = rgb(0x1463D8);
constexpr Color kGrey = rgb(0x4F5058);
constexpr Color kOff = rgb(0x75767C);

constexpr float kMinWidth = 640, kMinHeight = 480, kSmallUpTo = 820;
// The spine of the page view, and the room its Play star needs at the right edge of the window.
constexpr float kSpineX = 40, kSpineY = 38, kSpineWidth = 72, kPlayRoom = 152;

// One thing on the screen that reacts, rebuilt with every render().
struct Item {
    std::string id;
    Rect box;        // real pixels
    Rect clip;       // real pixels, what of it is visible
    int layer = 0;   // 0 page, 1 open list, 2 dialog
    int scroll = 0;  // 0 fixed, 1 sheet, 2 open list
    bool focusable = true;
    bool enabled = true;
    bool typing = false;  // a text field: Space is a character there, not a choice
    std::string why;      // said when a disabled item is chosen
    std::function<void()> act;
    std::function<void(int)> adjust;  // left -1, right +1
    std::function<void(Point)> drag;  // while the button is down, logical units
};

struct PageRef {
    std::string id, title, line;
};

struct Dialog {
    std::string title, text;
    std::vector<std::string> buttons;
    bool error = false;
    bool question = false;  // ask() waits for it
    int fallback = 0;
    std::string back;             // what had the focus before
    std::function<void()> act{};  // of the second button, see BoxView::offer
};

// A long running action on its own thread.
struct Job : Progress {
    std::string control;  // the button that started it, "" for none
    std::thread thread;
    std::mutex lock;
    double fraction = 0;
    std::string text;
    std::atomic<bool> cancel{false}, done{false};

    void report(double f, const std::string& t) override {
        std::lock_guard<std::mutex> guard(lock);
        fraction = f;
        text = t;
    }
    bool cancelled() override { return cancel; }
};

struct BoxView::Impl {
    BoxView& self;
    Theme theme;
    Launcher* launcher = nullptr;
    Host host;
    Canvas canvas;
    float scale = 1, width = 1180, height = 740;  // logical units
    std::thread::id ui_thread = std::this_thread::get_id();

    // ---- what is shown ----
    bool page_view = false;
    std::string page;   // id of the open page
    std::string focus;  // item with the focus
    std::string hover, pressed;
    std::string open;     // control with an open list
    std::string capture;  // item that waits for a key
    std::string edit;     // item that is typed into
    size_t caret = 0;
    std::string search, own;  // search field, own value of a list
    int selected_mod = 0, drag_mod = -1;
    std::map<std::string, float> scrolls;  // by page id, and "" for the open list
    float scroll_max = 0, list_scroll_max = 0;
    std::string laid_out;      // whose scroll_max that is: the open page or list of the last draw()
    bool hover_again = false;  // the wheel moved the page under the mouse
    float scroll_grab = -1;    // where the thumb of the scroll bar is held, from its top; -1: not held
    bool keys_used = true;     // false: the mouse was used last, no ring and no hints
    bool pad_used = false;
    bool ensure_visible = false;
    bool dirty = true;
    bool closing = false;
    bool motion = true;
    Point mouse;

    std::deque<Dialog> dialogs;
    int answer = -1;
    std::string note;
    bool note_bad = false;
    Rect notice_box;  // where the message lies, real pixels; empty without one
    double note_left = 0;
    std::map<std::string, float> anims;
    bool animating = false;
    double frame_seconds = 0;

    std::unique_ptr<Job> job;
    std::vector<Mod> mods_snapshot;  // shown while a job may write the list

    // messages and questions of a job thread
    std::mutex inbox_lock;
    std::condition_variable answered;
    std::vector<std::function<void()>> inbox;
    int worker_answer = -1;

    std::map<std::string, std::shared_ptr<CustomControl>> custom;
    std::vector<Item> items;
    std::string picture_folder = "\x01";
    Picture picture;                    // title picture from the player's data
    Picture soft;                       // the shown title picture, blurred, for the spine
    const uint32_t* soft_of = nullptr;  // the pixels it was made from

    Impl(BoxView& v, Theme t) : self(v), theme(std::move(t)) {}

    // ---- box_view.cpp ----
    std::string tr(const std::string& english, const std::vector<std::string>& parts = {}) const;
    std::vector<PageRef> pages() const;
    const std::vector<Mod>& mods() const;
    bool busy() const { return job != nullptr; }
    // While a job runs only its own button reacts: nothing may change what its thread reads.
    bool busy_blocks(const std::string& control) const { return job && job->control != control; }
    std::string blocker();  // why Play is off, "" if it is not
    bool dark_table() const;
    Color table_focus() const { return dark_table() ? theme.hot : kBlue; }
    float anim(const std::string& key, float target, float seconds = 0.12f);
    int top_layer() const;
    const Item* item(const std::string& id) const;
    void say(const std::string& text, bool bad);
    void add_dialog(Dialog dialog);
    void go(bool to_page, const std::string& page_id);
    void leave_page();  // back to the main view, the focus on the page's piece
    void focus_first();
    void navigate(int dx, int dy);
    void activate(const std::string& id);
    void play();
    void exit();
    void set_value(const std::string& control, const std::string& value);
    void start_edit(const std::string& id);
    void end_edit();
    std::string edited_text() const;
    void set_edited_text(const std::string& value);
    void press_button(const std::string& control);
    void install_mod();
    void start_job(const std::string& control, const std::function<void(Job&)>& work);
    void finish_job();
    void browse(const std::string& control);
    void to_problem();
    void drain_inbox();
    std::string scrolled() const { return open.empty() ? "page " + page : "list " + open; }
    std::string under(float x, float y) const;  // the item at a real pixel, as last drawn

    // the mouse
    void drag_pressed(Point logical);
    void press(const std::string& id, const Item* hit, Point logical);
    void release(const std::string& id);

    // keys, in the order BoxView::key hands them on
    void bind_key(const KeyInput& k);
    void clear_key(const std::string& cap);
    void set_keys(const Control& control, const std::vector<std::string>& keys);
    bool edit_key(const KeyInput& k);  // true: the key goes on to command_key
    void take_own_value();             // Enter in the own value of an open list
    void command_key(const KeyInput& k);
    bool move_mod(const Item* current, const KeyInput& k, const char* way);
    bool enter_results(const Item* current);
    void adjust_or_navigate(const Item* current, int step);
    void tab(int step);
    void back_out();
    void turn_page(int step);
    void open_search();

    // ---- box_draw.cpp ----
    void draw();
};

}  // namespace re::launcher::ui
