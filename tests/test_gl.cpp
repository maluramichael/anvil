// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The OpenGL 3.3 parts (re/gl/*.h): every pixel of a drawn frame against a picture computed here. The window stays
// hidden. Without OpenGL the tests say so; ANVIL_TEST_GL=1 makes that a failure and also shows a frame in a window
// (Linux: under xvfb).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include "re/gl/api.h"
#include "re/gl/frame.h"
#include "re/gl/program.h"
#include "re/gl/stream_buffer.h"
#include "re/sdl/window.h"
#include "re/test.h"

using namespace re::gl;
using re::test::check;

static_assert(std::is_same_v<re::sdl::GlConfig, re::GlConfig>);

namespace {

constexpr int kWidth = 64;
constexpr int kHeight = 48;
constexpr uint32_t kBackground = 0xff204060;
constexpr uint32_t kTriangle = 0xffff8010;

void set_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    ::setenv(name, value, 1);
#endif
}

bool gl_required() {
    const char* v = std::getenv("ANVIL_TEST_GL");
    return v && *v && std::string(v) != "0";
}

// Window with OpenGL on the real video driver, nullptr without OpenGL.
std::unique_ptr<re::sdl::Window> gl_window(bool background) {
#if defined(__APPLE__)
    set_env("SDL_VIDEODRIVER", "cocoa");
#elif defined(_WIN32)
    set_env("SDL_VIDEODRIVER", "windows");
#else
    set_env("SDL_VIDEODRIVER", "x11");
#endif
    set_env("ANVIL_BACKGROUND", "");
    re::sdl::GlConfig config;
    config.background = background;
    config.vsync = false;
    try {
        return std::make_unique<re::sdl::Window>("anvil test", 320, 240, config);
    } catch (const std::runtime_error& e) {
        check(!gl_required(), std::string("OpenGL not tested here: ") + e.what());
        return nullptr;
    }
}

std::string error_of(const std::function<void()>& call) {
    try {
        call();
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

bool contains(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

// A vertex as Direct3D games have it: pixels from the top left with centres at whole numbers, D3DCOLOR.
struct Vertex {
    float x, y, z;
    float u, v;
    uint32_t color;
};

constexpr const char* kVertexShader = R"(layout(location = 0) in vec3 position;
layout(location = 1) in vec2 texture_position;
layout(location = 2) in vec4 color;
uniform vec2 target_size;
out vec2 uv;
out vec4 tint;
void main() {
    uv = texture_position;
    tint = re_from_d3d_color(color);
    gl_Position = re_from_d3d_pixel(position.xy, position.z, target_size);
})";

constexpr const char* kFragmentShader = R"(uniform sampler2D picture;
in vec2 uv;
in vec4 tint;
layout(location = 0) out vec4 result;
void main() {
    result = texture(picture, uv) * tint;
})";

// What a backend has: program, vertex array on the stream buffer, textures.
class Painter {
public:
    explicit Painter(const Api& gl, size_t buffer_size = 4096)
        : gl_(gl), program_(gl, "painter", kVertexShader, kFragmentShader), buffer_(gl, buffer_size) {
        gl_.glGenVertexArrays(1, &vertex_array_);
        gl_.glBindVertexArray(vertex_array_);
        gl_.glBindBuffer(GL_ARRAY_BUFFER, buffer_.id());
        const auto at = [](size_t offset) { return reinterpret_cast<const void*>(offset); };
        gl_.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), at(offsetof(Vertex, x)));
        gl_.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), at(offsetof(Vertex, u)));
        gl_.glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), at(offsetof(Vertex, color)));
        for (GLuint i = 0; i < 3; ++i) gl_.glEnableVertexAttribArray(i);
    }
    ~Painter() {
        gl_.glDeleteVertexArrays(1, &vertex_array_);
        gl_.glDeleteTextures(GLsizei(textures_.size()), textures_.data());
    }
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    GLuint texture(const std::vector<uint32_t>& argb, int width, int height) {
        GLuint id = 0;
        gl_.glGenTextures(1, &id);
        textures_.push_back(id);
        gl_.glBindTexture(GL_TEXTURE_2D, id);
        gl_.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GLint(GL_NEAREST));
        gl_.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GLint(GL_NEAREST));
        gl_.glTexImage2D(GL_TEXTURE_2D, 0, GLint(GL_RGBA8), width, height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV,
                         argb.data());
        return id;
    }

    void draw(const std::vector<Vertex>& vertices, GLuint texture, int width, int height) {
        program_.use();
        gl_.glUniform2f(program_.uniform("target_size"), GLfloat(width), GLfloat(height));
        gl_.glBindTexture(GL_TEXTURE_2D, texture);
        gl_.glBindVertexArray(vertex_array_);
        const size_t offset = buffer_.append(vertices.data(), vertices.size() * sizeof(Vertex), sizeof(Vertex));
        gl_.glDrawArrays(GL_TRIANGLES, GLint(offset / sizeof(Vertex)), GLsizei(vertices.size()));
    }

    const StreamBuffer& buffer() const { return buffer_; }

private:
    const Api& gl_;
    Program program_;
    StreamBuffer buffer_;
    GLuint vertex_array_ = 0;
    std::vector<GLuint> textures_;
};

// Rectangle over the pixels left..left+w-1, top..top+h-1. Its edges lie between two pixel centres.
std::vector<Vertex> rectangle(int left, int top, int w, int h, float z, uint32_t color) {
    const float x0 = float(left) - 0.5f, y0 = float(top) - 0.5f, x1 = x0 + float(w), y1 = y0 + float(h);
    const Vertex a = {x0, y0, z, 0, 0, color}, b = {x1, y0, z, 1, 0, color};
    const Vertex c = {x0, y1, z, 0, 1, color}, d = {x1, y1, z, 1, 1, color};
    return {a, b, c, c, b, d};
}

// Every texel has a colour of its own.
std::vector<uint32_t> test_texture(int w, int h) {
    std::vector<uint32_t> texels;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            texels.push_back(0xff000000u | uint32_t(x * 30) << 16 | uint32_t(y * 40) << 8 | uint32_t(200 - x - y));
    return texels;
}

void clear(const Api& gl, uint32_t argb) {
    const auto part = [&](int shift) { return GLfloat(argb >> shift & 0xff) / 255.0f; };
    gl.glClearColor(part(16), part(8), part(0), part(24));
    gl.glClearDepth(1);
    gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

std::string hex(uint32_t value) {
    char text[16] = {};
    std::snprintf(text, sizeof(text), "%08x", unsigned(value));
    return text;
}

void check_picture(const std::vector<uint32_t>& got, const std::vector<uint32_t>& wanted, int width,
                   const std::string& what) {
    if (got.size() != wanted.size()) {
        check(false, what + ": " + std::to_string(got.size()) + " pixels, not " + std::to_string(wanted.size()));
        return;
    }
    size_t wrong = 0, first = 0;
    for (size_t i = got.size(); i-- > 0;)
        if (got[i] != wanted[i]) ++wrong, first = i;
    std::string detail = " (" + std::to_string(got.size()) + " pixels)";
    if (wrong)
        detail = ": " + std::to_string(wrong) + " pixels differ, first at " + std::to_string(first % size_t(width)) +
                 "," + std::to_string(first / size_t(width)) + ": " + hex(got[first]) + " instead of " +
                 hex(wanted[first]);
    check(wrong == 0, what + detail);
}

// A triangle in front of a textured rectangle drawn after it, so depth decides where they overlap.
void draw_scene(const Api& gl, Painter& painter, const Frame& frame) {
    const GLuint white = painter.texture({0xffffffffu}, 1, 1);
    const GLuint picture = painter.texture(test_texture(8, 6), 8, 6);
    frame.bind();
    gl.glEnable(GL_DEPTH_TEST);
    gl.glDepthFunc(GL_LESS);
    clear(gl, kBackground);
    // Right angle at the top left, the long edge from 41.25,4 to 4,41.25: no pixel centre lies on an edge.
    painter.draw({{3.5f, 3.5f, 0.25f, 0, 0, kTriangle},
                  {41.75f, 3.5f, 0.25f, 0, 0, kTriangle},
                  {3.5f, 41.75f, 0.25f, 0, 0, kTriangle}},
                 white, frame.width(), frame.height());
    painter.draw(rectangle(20, 10, 32, 24, 0.5f, 0xffffffffu), picture, frame.width(), frame.height());
}

std::vector<uint32_t> scene_picture(int width, int height) {
    const std::vector<uint32_t> texels = test_texture(8, 6);
    std::vector<uint32_t> picture;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint32_t color = kBackground;
            if (x >= 20 && x < 52 && y >= 10 && y < 34) color = texels[size_t(y - 10) / 4 * 8 + size_t(x - 20) / 4];
            if (x >= 4 && y >= 4 && x + y <= 45) color = kTriangle;
            picture.push_back(color);
        }
    }
    return picture;
}

}  // namespace

RE_TEST(gl_api_errors) {
    // Works without OpenGL: the loader is asked for every function, and the error names the missing ones.
    const std::string error = error_of([] { const Api api([](const char*) -> void* { return nullptr; }); });
    check(contains(error, "missing: glGetString,") && contains(error, ", glBlitFramebuffer,"),
          "missing functions are named (" + error.substr(0, 60) + "...)");

    const std::unique_ptr<re::sdl::Window> window = gl_window(true);
    if (!window) return;
    const std::string one = error_of([] {
        const Api api([](const char* name) {
            return std::string(name) == "glBlitFramebuffer" ? nullptr : re::sdl::Window::gl_proc(name);
        });
    });
    check(one == "OpenGL functions missing: glBlitFramebuffer", "one missing function: " + one);

    const Api gl;
    std::printf("OpenGL %s, %s\n", reinterpret_cast<const char*>(gl.glGetString(GL_VERSION)),
                reinterpret_cast<const char*>(gl.glGetString(GL_RENDERER)));
    check(error_of([&] { gl.check("nothing"); }).empty(), "no error, no exception");
    gl.glEnable(0xffff);
    const std::string wrong = error_of([&] { gl.check("the test"); });
    check(wrong == "OpenGL, the test: GL_INVALID_ENUM", "check names error and place: " + wrong);
    check(error_of([&] { gl.check("nothing"); }).empty(), "an error is reported once");
}

RE_TEST(gl_frame_every_pixel) {
    const std::unique_ptr<re::sdl::Window> window = gl_window(true);
    if (!window) return;
    const Api gl;
    Frame frame(gl, kWidth, kHeight);
    Painter painter(gl);
    draw_scene(gl, painter, frame);
    check_picture(frame.read(), scene_picture(kWidth, kHeight), kWidth, "triangle over textured rectangle");

    // 24 bit depth: 16 bits cannot tell these three apart.
    constexpr float kStep = 1.0f / (1 << 20);
    const GLuint white = painter.texture({0xffffffffu}, 1, 1);
    clear(gl, kBackground);
    painter.draw(rectangle(0, 0, kWidth, kHeight, 0.5f, 0xff00ff00u), white, kWidth, kHeight);
    painter.draw(rectangle(0, 0, kWidth, kHeight, 0.5f + kStep, 0xffff0000u), white, kWidth, kHeight);
    const std::vector<uint32_t> green(size_t(kWidth * kHeight), 0xff00ff00u);
    check_picture(frame.read(), green, kWidth, "a step of 2^-20 behind is hidden");
    painter.draw(rectangle(0, 0, kWidth, kHeight, 0.5f - kStep, 0xff0000ffu), white, kWidth, kHeight);
    const std::vector<uint32_t> blue(size_t(kWidth * kHeight), 0xff0000ffu);
    check_picture(frame.read(), blue, kWidth, "a step of 2^-20 in front is seen");

    // Another size: the viewport follows, a scissor left over from before does not cut.
    gl.glEnable(GL_SCISSOR_TEST);
    gl.glScissor(0, 0, 5, 5);
    frame.resize(100, 50);
    check(frame.width() == 100 && frame.height() == 50, "new size");
    draw_scene(gl, painter, frame);
    check_picture(frame.read(), scene_picture(100, 50), 100, "after resize");
    frame.resize(100, 50);
    check_picture(frame.read(), scene_picture(100, 50), 100, "the same size keeps the picture");

    check(contains(error_of([&] { frame.resize(0, 50); }), "without a size"), "an empty size is refused");
    const std::string huge = error_of([&] { frame.resize(1 << 24, 16); });
    check(contains(huge, "frame of 16777216x16"), "too large: " + huge);
    frame.resize(kWidth, kHeight);
    draw_scene(gl, painter, frame);
    check_picture(frame.read(), scene_picture(kWidth, kHeight), kWidth, "the frame works again after a refusal");
    gl.check("the scene");
}

RE_TEST(gl_from_d3d_clip) {
    // Clip coordinates of Direct3D with a w: z = 0 is the near plane, and the picture is the one of the pixels.
    const std::unique_ptr<re::sdl::Window> window = gl_window(true);
    if (!window) return;
    const Api gl;
    const Frame frame(gl, 16, 8);
    const Program program(gl, "clip",
                          "uniform vec2 target_size;\n"
                          "uniform vec4 corners[4];\n"
                          "void main() { gl_Position = re_from_d3d_clip(corners[gl_VertexID], target_size); }",
                          "layout(location = 0) out vec4 result;\nvoid main() { result = vec4(1.0); }");
    GLuint vertex_array = 0;
    gl.glGenVertexArrays(1, &vertex_array);
    gl.glBindVertexArray(vertex_array);
    // Pixels 2..9 and 1..4: Direct3D puts x of the clip space at (x / w + 1) * 8, the edges at 1.5 and 9.5.
    const auto draw = [&](float z) {
        const float w = 2.0f;
        const float x0 = (1.5f / 8 - 1) * w, x1 = (9.5f / 8 - 1) * w, y0 = (1 - 0.5f / 4) * w, y1 = (1 - 4.5f / 4) * w;
        const GLfloat corners[] = {x0, y0, z * w, w, x1, y0, z * w, w, x0, y1, z * w, w, x1, y1, z * w, w};
        frame.bind();
        clear(gl, 0xff000000u);
        program.use();
        gl.glUniform2f(program.uniform("target_size"), 16, 8);
        gl.glUniform4fv(program.uniform("corners"), 4, corners);
        gl.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        return frame.read();
    };
    std::vector<uint32_t> wanted;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 16; ++x) wanted.push_back(x >= 2 && x < 10 && y >= 1 && y < 5 ? 0xffffffffu : 0xff000000u);
    check_picture(draw(0.001f), wanted, 16, "just behind the near plane");
    check_picture(draw(0.999f), wanted, 16, "just before the far plane");
    const std::vector<uint32_t> empty(size_t(16 * 8), 0xff000000u);
    check_picture(draw(-0.01f), empty, 16, "z below 0 is cut off");
    gl.glDeleteVertexArrays(1, &vertex_array);
    gl.check("clip");
}

RE_TEST(gl_program_errors) {
    const std::unique_ptr<re::sdl::Window> window = gl_window(true);
    if (!window) return;
    const Api gl;
    const std::string vertex = "void main() { gl_Position = vec4(0.0); }";
    const std::string fragment = "layout(location = 0) out vec4 result;\nvoid main() { result = vec4(1.0); }";
    check(error_of([&] { const Program p(gl, "good", vertex, fragment); }).empty(), "both shaders compile");

    std::string error = error_of([&] {
        const Program p(gl, "sky", vertex,
                        "layout(location = 0) out vec4 result;\n\nvoid main() { result = nonsense; }");
    });
    check(contains(error, "Fragment shader sky does not compile"), "stage and name in the error: " + error);
    check(contains(error, "nonsense") && contains(error, "0:3"), "text of the driver with the line of the source");
    error = error_of([&] { const Program p(gl, "sky", "void main() { gl_Position = rubbish; }", fragment); });
    check(contains(error, "Vertex shader sky") && contains(error, "rubbish") && contains(error, "0:1"),
          "vertex shader: line 1 is the first line of the source");
    // Some drivers accept an input nobody writes, but none one of another type.
    error = error_of([&] {
        const Program p(gl, "sky", "out vec3 light;\nvoid main() { light = vec3(1.0); gl_Position = vec4(0.0); }",
                        "in vec4 light;\nlayout(location = 0) out vec4 result;\nvoid main() { result = light; }");
    });
    check(contains(error, "Shader program sky does not link") && contains(error, "light"), "link: " + error);

    const Program block(gl, "block", vertex,
                        "layout(std140) uniform Light { vec4 light; };\nlayout(location = 0) out vec4 result;\n"
                        "void main() { result = light; }");
    check(block.bind_block("Light", 2) && !block.bind_block("Dark", 2), "uniform block by its name");
    check(block.uniform("missing") == -1, "unknown uniform: -1");
    gl.check("programs");
}

RE_TEST(gl_stream_buffer_pieces) {
    // Many draws in one frame through a buffer that holds only two of them: no draw may lose its vertices.
    const std::unique_ptr<re::sdl::Window> window = gl_window(true);
    if (!window) return;
    const Api gl;
    const Frame frame(gl, kWidth, kHeight);
    Painter painter(gl, 13 * sizeof(Vertex) + 5);
    const GLuint white = painter.texture({0xffffffffu}, 1, 1);
    gl.glDisable(GL_DEPTH_TEST);
    frame.bind();
    clear(gl, kBackground);
    std::vector<uint32_t> wanted;
    const auto color = [](int x, int y) { return 0xff000000u | uint32_t(x * 5) << 16 | uint32_t(y * 7); };
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) wanted.push_back(color(x / 4, y / 4));
    for (int y = 0; y < kHeight / 4; ++y)
        for (int x = 0; x < kWidth / 4; ++x)
            painter.draw(rectangle(x * 4, y * 4, 4, 4, 0.5f, color(x, y)), white, kWidth, kHeight);
    check_picture(frame.read(), wanted, kWidth, "192 rectangles");

    // One piece larger than the buffer.
    std::vector<Vertex> all;
    for (int y = 0; y < kHeight / 4; ++y) {
        for (int x = 0; x < kWidth / 4; ++x) {
            const std::vector<Vertex> one = rectangle(x * 4, y * 4, 4, 4, 0.5f, color(x, y));
            all.insert(all.end(), one.begin(), one.end());
        }
    }
    clear(gl, kBackground);
    painter.draw(all, white, kWidth, kHeight);
    check_picture(frame.read(), wanted, kWidth, "one draw larger than the buffer");
    check(painter.buffer().capacity() >= all.size() * sizeof(Vertex), "the buffer grew");

    StreamBuffer buffer(gl, 100);
    const char data[60] = {};
    GLint before = 0, after = 0;
    gl.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &before);
    check(buffer.append(data, 10, 12) == 0 && buffer.append(data, 5, 12) == 12 && buffer.append(data, 0, 12) == 24,
          "pieces start at multiples of the alignment");
    check(buffer.append(data, 60, 12) == 24 && buffer.append(data, 20, 12) == 0 && buffer.capacity() == 100,
          "a full buffer starts again at 0");
    gl.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &after);
    check(before == after, "GL_ARRAY_BUFFER keeps its buffer");
    check(contains(error_of([&] { buffer.append(data, 1, 0); }), "alignment 0"), "alignment 0 is refused");
    gl.check("stream buffer");
}

RE_TEST(gl_frame_copy) {
    // copy_to turns the picture around for a window. Here the target is a second frame, so its rows arrive in reverse.
    const std::unique_ptr<re::sdl::Window> window = gl_window(true);
    if (!window) return;
    const Api gl;
    const Frame frame(gl, kWidth, kHeight);
    Painter painter(gl);
    draw_scene(gl, painter, frame);
    const std::vector<uint32_t> scene = scene_picture(kWidth, kHeight);
    for (const int border : {0, 3}) {
        const int width = kWidth + 2 * border, height = kHeight + 2 * border;
        const Frame target(gl, width, height);
        gl.glEnable(GL_SCISSOR_TEST);
        gl.glScissor(0, 0, 5, 5);
        frame.copy_to(target.id(), width, height);
        std::vector<uint32_t> wanted(size_t(width) * size_t(height), 0xff000000u);
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x)
                wanted[size_t(height - 1 - border - y) * size_t(width) + size_t(border + x)] =
                    scene[size_t(y) * size_t(kWidth) + size_t(x)];
        check_picture(target.read(), wanted, width, "copy with a border of " + std::to_string(border));
    }
    frame.show(*window);
    gl.check("copy");
}

RE_TEST(gl_frame_shown) {
    if (!gl_required()) {
        std::printf("ANVIL_TEST_GL is not set: no window is shown\n");
        return;
    }
    const std::unique_ptr<re::sdl::Window> window = gl_window(false);
    if (!window) return;
    window->pump_messages();
    const int width = window->width(), height = window->height();
    const Api gl;
    const Frame frame(gl, width, height);
    Painter painter(gl);
    draw_scene(gl, painter, frame);
    frame.copy_to(0, width, height);
    std::vector<uint32_t> pixels(size_t(width) * size_t(height));
    gl.glReadPixels(0, 0, width, height, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, pixels.data());
    for (uint32_t& pixel : pixels) pixel |= 0xff000000u;  // the window may have no alpha
    std::vector<uint32_t> wanted;
    const std::vector<uint32_t> scene = scene_picture(width, height);
    for (int y = height; y-- > 0;)
        wanted.insert(wanted.end(), scene.begin() + std::ptrdiff_t(y) * width,
                      scene.begin() + std::ptrdiff_t(y + 1) * width);
    check_picture(pixels, wanted, width, "the window shows the frame, row 0 on top");
    frame.show(*window);
    gl.check("show");
}
