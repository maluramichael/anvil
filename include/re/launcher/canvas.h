// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// A small software renderer for the launcher view: anti-aliased polygons, pictures and text into an ARGB image, under
// an affine transform (turned and slanted pieces cost nothing extra). No window, no system calls except for reading a
// fallback font, so every screen of a launcher can be rendered and compared in a test. PNG in and out.
#pragma once
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

#include "re/launcher/picture.h"

namespace re::launcher::ui {

using Color = uint32_t;  // 0xAARRGGBB, straight alpha

constexpr Color rgb(uint32_t hex) {
    return 0xFF000000u | hex;
}
constexpr Color with_alpha(Color c, int alpha) {
    return (c & 0x00FFFFFFu) | (static_cast<uint32_t>(alpha) << 24);
}
// t = 0: a, t = 1: b.
Color mix(Color a, Color b, float t);
// Contrast ratio of two opaque colours after WCAG 2, 1 to 21.
double contrast(Color a, Color b);

struct Point {
    float x = 0, y = 0;
};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
    Rect grown(float by) const { return {x - by, y - by, w + 2 * by, h + 2 * by}; }
    Rect moved(float dx, float dy) const { return {x + dx, y + dy, w, h}; }
    Rect intersect(const Rect& o) const;
};

// x' = a x + c y + e, y' = b x + d y + f
struct Matrix {
    float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    Point apply(Point p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
    Matrix operator*(const Matrix& m) const;  // first m, then this
    Matrix inverse() const;
    static Matrix translate(float x, float y) { return {1, 0, 0, 1, x, y}; }
    static Matrix scale(float x, float y) { return {x, 0, 0, y, 0, 0}; }
    static Matrix rotate(float degrees);
    static Matrix skew_y(float degrees);
    // m around the point (x, y) instead of the origin.
    static Matrix around(float x, float y, const Matrix& m) { return translate(x, y) * m * translate(-x, -y); }
};

using Contour = std::vector<Point>;
using Path = std::vector<Contour>;  // non-zero winding

Contour rect_contour(const Rect& r);
Contour round_rect_contour(const Rect& r, float radius);
Contour circle_contour(float cx, float cy, float radius);
// A ring segment from angle from to to (degrees, 0 is up, clockwise).
Contour arc_contour(float cx, float cy, float outer, float inner, float from, float to);

// The six cuts of Archivo that come with anvil (third_party/archivo, OFL 1.1).
enum class Face { Regular, SemiBold, Bold, Black, NarrowBold, NarrowExtraBold };

struct TextStyle {
    Face face = Face::Regular;
    float size = 15;    // em in the units of the canvas
    float spacing = 0;  // letter spacing in em
};

class Canvas {
public:
    Canvas() = default;
    Canvas(int width, int height) { resize(width, height); }
    void resize(int width, int height);  // contents undefined afterwards
    int width() const { return width_; }
    int height() const { return height_; }
    const uint32_t* data() const { return pixels_.data(); }
    uint32_t pixel(int x, int y) const { return pixels_[static_cast<size_t>(y) * width_ + x]; }
    Picture picture() const { return {width_, height_, pixels_}; }

    // ---- state: everything below is in units of the current transform ----
    void save();
    void restore();
    void transform(const Matrix& m);  // applied to what is drawn from now on, inside the transforms before
    const Matrix& matrix() const { return matrix_; }
    void clip(const Rect& r);          // intersects the clip with the box around r
    Rect clip_bounds() const;          // in device pixels
    Rect device(const Rect& r) const;  // the box around r on the screen

    // ---- drawing ----
    void clear(Color c);
    void fill(const Path& path, Color c);
    void fill(const Contour& contour, Color c) { fill(Path{contour}, c); }
    void rect(const Rect& r, Color c);
    void polygon(std::initializer_list<Point> points, Color c) { fill(Contour(points), c); }
    void round_rect(const Rect& r, float radius, Color c) { fill(round_rect_contour(r, radius), c); }
    void circle(float cx, float cy, float radius, Color c) { fill(circle_contour(cx, cy, radius), c); }
    // A frame of the given width inside r.
    void frame(const Rect& r, float width, Color c, float radius = 0);
    // A straight line with flat ends.
    void line(Point from, Point to, float width, Color c);
    // The source rectangle of the picture, drawn into dst. Bilinear; the alpha of the picture counts.
    void image(const Picture& p, const Rect& dst, const Rect& source);
    void image(const Picture& p, const Rect& dst) { image(p, dst, {0, 0, float(p.width), float(p.height)}); }
    // Fills dst with the picture, cropped, never stretched; focus says which part stays (0.5: the middle).
    void cover(const Picture& p, const Rect& dst, float focus_x = 0.5f, float focus_y = 0.5f);

    // ---- text ----
    float text_width(const std::string& utf8, const TextStyle& s);
    static float line_height(const TextStyle& s) { return s.size * 1.35f; }
    // (x, y) is the left end of the baseline.
    void text_at(float x, float y, const std::string& utf8, const TextStyle& s, Color c);
    // Left aligned and vertically centred on capitals in a box of one line, top at y.
    void text(float x, float y, const std::string& utf8, const TextStyle& s, Color c) {
        text_at(x, y + line_height(s) * 0.5f + s.size * 0.35f, utf8, s, c);
    }
    // Words into lines of at most width; a word that is too long is cut, '\n' breaks.
    std::vector<std::string> wrap(const std::string& utf8, const TextStyle& s, float width);
    // The text cut to width with "..." at the end; keep_end: at the start (paths).
    std::string fit(const std::string& utf8, const TextStyle& s, float width, bool keep_end = false);

private:
    struct State {
        Matrix matrix;
        int x0, y0, x1, y1;  // clip in pixels
    };
    void blend_span(int x, int y, const float* coverage, int count, Color c);
    void blend(uint32_t& to, Color c, int alpha) const;

    int width_ = 0, height_ = 0;
    std::vector<uint32_t> pixels_;
    Matrix matrix_;
    int clip_x0_ = 0, clip_y0_ = 0, clip_x1_ = 0, clip_y1_ = 0;
    std::vector<State> stack_;
    std::vector<float> cells_;
    // Scratch of fill(), a member so that nothing stays behind a canvas (the leak check of a game counts that).
    Path device_path_;
    // Scaled pictures, kept from the second frame on that draws them alike: the spine and the title picture stand still
    // while a page scrolls, and scaling them was most of a frame.
    struct Scaled {
        const uint32_t* source = nullptr;
        uint32_t stamp = 0;  // of some of its pixels, in case another picture gets the same address
        float place[14] = {};
        int box[4] = {};
        std::vector<Color> pixels;  // empty until it is drawn a second time
        unsigned used = 0;
    };
    std::vector<Scaled> scaled_;
    unsigned scaled_clock_ = 0;
};

// PNG with 8 bits per channel (grey, RGB, palette, with or without alpha), not interlaced. false for anything else.
bool decode_png(const void* data, size_t size, Picture* out);
bool load_png(const std::string& path, Picture* out);
// RGBA, or RGB if every pixel is opaque.
std::string encode_png(const Picture& picture);

// One code point from utf8 at *at, advancing it; U+FFFD for broken bytes.
uint32_t next_utf8(const std::string& s, size_t* at);
void append_utf8(std::string* s, uint32_t code);

}  // namespace re::launcher::ui
