// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Performance display (re/perf.h): measuring, the text of the three levels and its own 5 x 8 font.
#include "re/perf.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace re::perf {
namespace {

constexpr double kUpdate = 0.25;  // numbers change at most this often (seconds)
constexpr double kWindow = 5.0;   // frame times kept for median and worst 1 %
constexpr double kRate = 1.0;     // frame rate and packets per second
constexpr double kGap = 2.0;      // longer than this between two frames: a pause, not a stutter
constexpr double kStale = 3.0;    // a latency older than this is unknown
constexpr std::size_t kMaxFrames = 5000;

constexpr std::uint32_t kPanel = 0xA0000000u;
constexpr std::uint32_t kWhite = 0xFFF0F0F0u;
constexpr std::uint32_t kGood = 0xFF60E060u;
constexpr std::uint32_t kFair = 0xFFFFD040u;
constexpr std::uint32_t kBad = 0xFFFF6060u;

constexpr int kAdvance = 6;       // glyph 5 wide plus one
constexpr int kLineHeight = 10;   // glyph 8 high plus two
constexpr int kPad = 2;           // border of the panel
constexpr int kCurveWidth = 120;  // one column per frame
constexpr int kCurveHeight = 24;
constexpr double kCurveMs = 50.0;  // full height of the curve
constexpr std::size_t kMaxName = 12;

struct Glyph {
    char c;
    std::uint8_t rows[8];  // bit 4 is the left column, row 6 is the baseline
};

constexpr Glyph kFont[] = {
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},       {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}},       {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},       {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}},       {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},       {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {'a', {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}},       {'b', {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x1E}},
    {'c', {0x00, 0x00, 0x0E, 0x10, 0x10, 0x11, 0x0E}},       {'d', {0x01, 0x01, 0x0D, 0x13, 0x11, 0x11, 0x0F}},
    {'e', {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}},       {'f', {0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08}},
    {'g', {0x00, 0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x0E}}, {'h', {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x11}},
    {'i', {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}},       {'j', {0x02, 0x00, 0x06, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'k', {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}},       {'l', {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'m', {0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x15}},       {'n', {0x00, 0x00, 0x16, 0x19, 0x11, 0x11, 0x11}},
    {'o', {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}},       {'p', {0x00, 0x00, 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10}},
    {'q', {0x00, 0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x01}}, {'r', {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}},
    {'s', {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E}},       {'t', {0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06}},
    {'u', {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}},       {'v', {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'w', {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}},       {'x', {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}},
    {'y', {0x00, 0x00, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x0E}}, {'z', {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}},       {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {'/', {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00}},       {':', {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},       {'_', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}},
    {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},       {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}},
    {'?', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}},
};

const Glyph* glyph(char c) {
    for (const Glyph& g : kFont)
        if (g.c == c) return &g;
    return nullptr;
}

// A player name in the letters of the font: lower case, one '?' for every other character (also a UTF-8 one).
std::string shown_name(const std::string& name) {
    std::string out;
    for (const char c : name) {
        if ((static_cast<unsigned char>(c) & 0xC0) == 0x80) continue;  // continuation byte of UTF-8
        if (out.size() == kMaxName) break;
        const char low = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        out += low == ' ' || glyph(low) ? low : '?';
    }
    return out;
}

std::string number(const char* format, double v) {
    char text[32];
    std::snprintf(text, sizeof text, format, std::min(v, 99999.0));
    return text;
}

std::string latency_text(double ms) {
    return ms < 0 ? std::string("-- ms") : number("%.0f ms", ms);
}

std::uint32_t latency_color(double ms) {
    if (ms < 0) return kWhite;
    return ms < 60 ? kGood : ms < 120 ? kFair : kBad;
}

}  // namespace

Level level_from(std::string_view name) {
    for (int i = 0; i < 3; ++i)
        if (name == kLevelNames[i]) return static_cast<Level>(i);
    return kDefaultLevel;
}

Corner corner_from(std::string_view name) {
    for (int i = 0; i < 4; ++i)
        if (name == kCornerNames[i]) return static_cast<Corner>(i);
    return kDefaultCorner;
}

void Display::set_level(Level level) {
    if (level == level_) return;
    if (level_ == Level::Off) restart();
    level_ = level;
    compose();
}

bool Display::key(int vk, bool ctrl) {
    if (!allowed_ || !ctrl || vk != kKey) return false;
    set_level(static_cast<Level>((static_cast<int>(level_) + 1) % 3));
    return true;
}

void Display::restart() {
    running_ = counting_ = rated_ = false;
    frames_.clear();
    stats_ = {};
}

void Display::frame() {
    if (level_ == Level::Off || !allowed_) return;
    frame(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

void Display::frame(double now) {
    if (level_ == Level::Off || !allowed_) return;
    const double seconds = now - last_;
    last_ = now;
    if (!running_ || seconds < 0 || seconds > kGap) {
        running_ = true;
        counting_ = false;
        frames_.clear();
        next_update_ = now + kUpdate;
        return;
    }
    frames_.push_back({now, seconds});
    while (frames_.front().time < now - kWindow || frames_.size() > kMaxFrames) frames_.pop_front();
    if (now < next_update_) return;
    next_update_ = now + kUpdate;
    update(now);
}

void Display::update(double now) {
    double second = 0;
    int count = 0;
    std::vector<double> ms;
    ms.reserve(frames_.size());
    for (const Frame& f : frames_) {
        ms.push_back(f.seconds * 1000.0);
        if (f.time > now - kRate) second += f.seconds, ++count;
    }
    stats_.fps = second > 0 ? count / second : 0;
    std::sort(ms.begin(), ms.end());
    stats_.median_ms = ms[ms.size() / 2];
    const std::size_t slowest = std::max<std::size_t>(1, ms.size() / 100);
    double sum = 0;
    for (std::size_t i = ms.size() - slowest; i < ms.size(); ++i) sum += ms[i];
    stats_.worst_ms = sum / static_cast<double>(slowest);

    for (Peer& p : peers_) {
        if (p.fresh)
            p.time = now, p.fresh = false;
        else if (now - p.time > kStale)
            p.ms = -1;
    }
    if (!counting_ || sent_ < base_.sent || received_ < base_.received) {  // first time, or a new session
        counting_ = true;
        rated_ = false;
        base_ = {now, sent_, received_};
    } else if (now - base_.time >= kRate) {
        sent_rate_ = static_cast<double>(sent_ - base_.sent) / (now - base_.time);
        received_rate_ = static_cast<double>(received_ - base_.received) / (now - base_.time);
        rated_ = true;
        base_ = {now, sent_, received_};
    }
    compose();
}

void Display::peer(const std::string& name, double latency_ms) {
    for (Peer& p : peers_)
        if (p.name == name) {
            p.ms = latency_ms;
            p.fresh = true;
            return;
        }
    peers_.push_back({name, latency_ms});
}

void Display::drop_peer(const std::string& name) {
    peers_.erase(std::remove_if(peers_.begin(), peers_.end(), [&](const Peer& p) { return p.name == name; }),
                 peers_.end());
}

void Display::packets(std::uint64_t sent, std::uint64_t received, std::int64_t lost) {
    sent_ = sent, received_ = received, lost_ = lost;
}

void Display::no_network() {
    peers_.clear();
    sent_ = received_ = 0;
    lost_ = -1;
    counting_ = rated_ = false;
}

void Display::compose() {
    dirty_ = true;
    text_.clear();
    if (level_ == Level::Off) return;
    const bool measured = stats_.fps > 0;
    const std::uint32_t fps_color = !measured                         ? kWhite
                                    : stats_.fps >= 0.9 * target_fps_ ? kGood
                                    : stats_.fps >= 0.5 * target_fps_ ? kFair
                                                                      : kBad;
    Line first{{(measured ? number("%.0f", stats_.fps) : std::string("--")) + " fps", fps_color}};
    if (level_ == Level::Small) {
        if (!peers_.empty()) {
            double worst = -1;
            for (const Peer& p : peers_) worst = std::max(worst, p.ms);
            first.push_back({"  " + latency_text(worst), latency_color(worst)});
        }
        text_.push_back(first);
        return;
    }
    first.push_back({"  " + (measured ? number("%.1f", stats_.median_ms) : std::string("--")) + " ms", kWhite});
    text_.push_back(first);
    text_.push_back({{"1% " + (measured ? number("%.1f", stats_.worst_ms) : std::string("--")) + " ms", kWhite}});
    for (const Peer& p : peers_)
        text_.push_back({{(p.name.empty() ? std::string("ping") : shown_name(p.name)) + "  ", kWhite},
                         {latency_text(p.ms), latency_color(p.ms)}});
    if (rated_ && (sent_ || received_))
        text_.push_back(
            {{"out " + number("%.0f", sent_rate_) + "/s  in " + number("%.0f", received_rate_) + "/s", kWhite}});
    if (lost_ >= 0) text_.push_back({{"lost " + number("%.0f", static_cast<double>(lost_)), lost_ ? kFair : kWhite}});
}

std::vector<std::string> Display::lines() const {
    std::vector<std::string> out;
    for (const Line& line : text_) {
        std::string s;
        for (const Span& span : line) s += span.text;
        out.push_back(s);
    }
    return out;
}

void Display::render() {
    const bool curve = level_ == Level::Detailed;
    std::size_t longest = 0;
    for (const std::string& s : lines()) longest = std::max(longest, s.size());
    int w = static_cast<int>(longest) * kAdvance - 1;
    if (curve) w = std::max(w, kCurveWidth);
    w += 2 * kPad;
    const int h = static_cast<int>(text_.size()) * kLineHeight - 2 + (curve ? kCurveHeight + 2 : 0) + 2 * kPad;
    pixels_.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), kPanel);
    const auto dot = [&](int x, int y, std::uint32_t color) { pixels_[static_cast<std::size_t>(y) * w + x] = color; };

    int y = kPad;
    for (std::size_t n = 0; n < text_.size(); ++n) {
        int x = kPad;
        for (const Span& span : text_[n])
            for (const char c : span.text) {
                if (const Glyph* g = glyph(c))
                    for (int row = 0; row < 8; ++row)
                        for (int col = 0; col < 5; ++col)
                            if (g->rows[row] & (0x10 >> col)) dot(x + col, y + row, span.color);
                x += kAdvance;
            }
        y += kLineHeight;
        if (curve && n == 1) {  // below frame rate and worst 1 %: one column per frame, the newest on the right
            const double target_ms = 1000.0 / target_fps_;
            const std::size_t count = std::min<std::size_t>(frames_.size(), kCurveWidth);
            for (std::size_t i = 0; i < count; ++i) {
                const double ms = frames_[frames_.size() - count + i].seconds * 1000.0;
                const std::uint32_t color = ms <= 1.1 * target_ms ? kGood : ms <= 2 * target_ms ? kFair : kBad;
                const int bar = std::clamp(static_cast<int>(ms / kCurveMs * kCurveHeight + 0.5), 1, kCurveHeight);
                const int cx = kPad + kCurveWidth - static_cast<int>(count) + static_cast<int>(i);
                for (int r = 0; r < bar; ++r) dot(cx, y + kCurveHeight - 1 - r, color);
            }
            y += kCurveHeight + 2;
        }
    }
    image_.width = w, image_.height = h;
    ++image_.revision;
}

const Image* Display::image(int window_w, int window_h) {
    if (level_ == Level::Off || !allowed_ || window_w <= 0 || window_h <= 0) return nullptr;
    if (dirty_) {
        render();
        dirty_ = false;
    }
    // 1 up to 719 lines, 2 at 720, 3 at 1080, 6 at 2160; smaller if a narrow window needs it.
    int scale = std::max(1, window_h / 360);
    while (scale > 1 && (image_.width + 8) * scale > window_w) --scale;
    const int margin = 4 * scale;
    const bool left = corner_ == Corner::TopLeft || corner_ == Corner::BottomLeft;
    const bool top = corner_ == Corner::TopLeft || corner_ == Corner::TopRight;
    image_.pixels = pixels_.data();  // a copied display has its own
    image_.scale = scale;
    image_.x = left ? margin : window_w - margin - image_.width * scale;
    image_.y = top ? margin : window_h - margin - image_.height * scale;
    return &image_;
}

void blend(const Image& image, std::uint32_t* frame, int frame_w, int frame_h, int pitch) {
    const int x0 = std::max(0, image.x), x1 = std::min(frame_w, image.x + image.width * image.scale);
    const int y0 = std::max(0, image.y), y1 = std::min(frame_h, image.y + image.height * image.scale);
    for (int y = y0; y < y1; ++y) {
        const std::uint32_t* from = image.pixels + static_cast<std::size_t>((y - image.y) / image.scale) * image.width;
        std::uint32_t* to = frame + static_cast<std::size_t>(y) * pitch;
        for (int x = x0; x < x1; ++x) {
            const std::uint32_t s = from[(x - image.x) / image.scale], d = to[x];
            const std::uint32_t a = (s >> 24) + (s >> 31);  // 0..256
            // Red and blue together, green on its own: two multiplications per pixel.
            const std::uint32_t rb = (((s & 0xFF00FF) * a + (d & 0xFF00FF) * (256 - a)) >> 8) & 0xFF00FF;
            const std::uint32_t g = (((s & 0x00FF00) * a + (d & 0x00FF00) * (256 - a)) >> 8) & 0x00FF00;
            to[x] = 0xFF000000u | rb | g;
        }
    }
}

}  // namespace re::perf
