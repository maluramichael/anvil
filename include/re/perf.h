// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Performance display of all games: frames per second, frame time and, in a network game, latency. The game reports
// every presented frame and what it knows about the network; the display hands back a small ready picture with straight
// alpha, which the game draws on top of its window.
//
//   re::perf::Display perf;
//   perf.set_level(re::perf::level_from(ini_value));
//   perf.set_allowed(!background && !autopilot && !recording && !screenshot_run);
//   ...every presented frame:
//   perf.frame();
//   if (const re::perf::Image* i = perf.image(window_w, window_h)) draw i->pixels at i->x, i->y, enlarged i->scale
//
// Draw it on the presented picture only, never into the game's own frame: then screenshots, recordings and comparisons
// with the original do not contain it. Off, every call returns at once. Nothing leaves the computer.
#pragma once
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "re/menu.h"
#include "re/vk.h"

namespace re::perf {

enum class Level { Off, Small, Detailed };
enum class Corner { TopLeft, TopRight, BottomLeft, BottomRight };

// The settings as every game stores them.
inline constexpr const char* kLevelKey = "performance_display";
inline constexpr const char* kCornerKey = "performance_corner";
inline constexpr const char* kLevelNames[] = {"off", "small", "detailed"};
inline constexpr const char* kCornerNames[] = {"top_left", "top_right", "bottom_left", "bottom_right"};
constexpr Level kDefaultLevel = Level::Off;
constexpr Corner kDefaultCorner = Corner::TopRight;

Level level_from(std::string_view name);    // unknown: off
Corner corner_from(std::string_view name);  // unknown: top right

// Ctrl plus this key goes to the next level, in every game (F11 and F12 alone belong to some of the originals).
constexpr int kKey = kVkF11;

// Two rows for the F10 menu; the ids are the ini keys, the choices are also their label ids.
inline std::vector<re::menu::Entry> menu_entries(const char* tab, const char* section) {
    using re::menu::Kind;
    return {
        {kLevelKey, tab, Kind::Choice, section, kLevelKey, static_cast<int>(kDefaultLevel), 0, 2, 1, kLevelNames},
        {kCornerKey, tab, Kind::Choice, section, kCornerKey, static_cast<int>(kDefaultCorner), 0, 3, 1, kCornerNames}};
}

struct Image {
    const std::uint32_t* pixels = nullptr;  // 0xAARRGGBB, straight alpha, rows width * 4 bytes apart
    int width = 0, height = 0;
    int x = 0, y = 0;            // top left corner in the window
    int scale = 1;               // each pixel covers scale x scale window pixels (nearest)
    std::uint32_t revision = 0;  // changes with the pixels: upload a texture only then
};

struct Stats {
    double fps = 0;        // of the last second
    double median_ms = 0;  // of the last five seconds
    double worst_ms = 0;   // mean of the slowest 1 % of them
};

class Display {
public:
    void set_level(Level level);
    Level level() const { return level_; }
    void set_corner(Corner corner) { corner_ = corner; }
    Corner corner() const { return corner_; }
    // false in test runs: image() stays empty and the key does nothing.
    void set_allowed(bool allowed) { allowed_ = allowed; }
    // What the game aims for, the measure for the colour of the frame rate (60 if never set).
    void set_target_fps(int fps) { target_fps_ = fps > 0 ? fps : 60; }

    // A key press: Ctrl+F11 goes to the next level. true: used up, the game ignores it and stores level().
    bool key(int vk, bool ctrl);

    // Once for every presented frame. Gaps of more than 2 s (pause, loading) and a clock that goes back do not count.
    void frame();
    void frame(double now_seconds);

    // Network game: round trip to the host or to each player, less than 0 if unknown. A value older than 3 s counts as
    // unknown. name "" is the only other side.
    void peer(const std::string& name, double latency_ms);
    void drop_peer(const std::string& name);
    // Running totals since the start of the session; lost less than 0 if the game does not know.
    void packets(std::uint64_t sent, std::uint64_t received, std::int64_t lost = -1);
    void no_network();  // back in single player: forgets peers and packets

    // The picture for a window of this size, nullptr if there is nothing to show. Valid until the next call.
    const Image* image(int window_w, int window_h);

    // As computed at most four times a second.
    const Stats& stats() const { return stats_; }
    std::vector<std::string> lines() const;

private:
    struct Span {
        std::string text;
        std::uint32_t color;
    };
    using Line = std::vector<Span>;
    struct Peer {
        std::string name;
        double ms = -1, time = 0;
        bool fresh = true;
    };
    struct Frame {
        double time, seconds;
    };
    struct Count {
        double time = 0;
        std::uint64_t sent = 0, received = 0;
    };

    void restart();
    void update(double now);
    void compose();
    void render();

    Level level_ = kDefaultLevel;
    Corner corner_ = kDefaultCorner;
    bool allowed_ = true, running_ = false, dirty_ = true;
    int target_fps_ = 60;
    double last_ = 0, next_update_ = 0;
    std::deque<Frame> frames_;
    Stats stats_;
    std::vector<Peer> peers_;
    bool counting_ = false, rated_ = false;
    std::uint64_t sent_ = 0, received_ = 0;
    std::int64_t lost_ = -1;
    Count base_;
    double sent_rate_ = 0, received_rate_ = 0;
    std::vector<Line> text_;
    std::vector<std::uint32_t> pixels_;
    Image image_;
};

// For games that draw in software: the picture over an XRGB or ARGB frame, clipped. pitch in pixels.
void blend(const Image& image, std::uint32_t* frame, int frame_w, int frame_h, int pitch);

}  // namespace re::perf
