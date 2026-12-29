// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The picture a game draws into with OpenGL, in memory of the graphics card and independent of the window.
#pragma once
#include <cstdint>
#include <vector>

#include "re/gl/api.h"

namespace re::gl {

// Framebuffer object with colour (RGBA, 8 bits each) and 24 bit depth. Row 0 is on top, as in Direct3D and in the
// software renderers: draw upside down (the functions of Program do it), y in glViewport and glScissor counts from the
// top. It works the same with a hidden window.
class Frame {
public:
    // Throws std::invalid_argument for an empty size and std::runtime_error when the driver has no such framebuffer.
    // Constructor and resize leave no renderbuffer and texture 0 bound, and this frame as the framebuffer.
    Frame(const Api& api, int width, int height);
    ~Frame();
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;

    // The content is undefined afterwards, unless the size stays the same: then nothing happens.
    void resize(int width, int height);
    // Draws go into this frame, as after SetRenderTarget in Direct3D: viewport over the whole frame, no scissor test.
    void bind() const;
    // The picture as 0xAARRGGBB, row 0 on top, alpha as the frame holds it. Waits until the card is done.
    std::vector<uint32_t> read() const;
    // Shows the frame pixel by pixel in the middle of the window with black borders and swaps. Does nothing in
    // background mode. Leaves the framebuffer of the window bound, without scissor test, and after drawing borders with
    // a black clear colour and all colours writable: bind() begins the next frame.
    void show(re::sdl::Window& window) const;
    // show() without the swap, into any framebuffer (0 is the window) of the given size. Row 0 of the frame becomes the
    // top row of a window, which is the last one for OpenGL.
    void copy_to(GLuint framebuffer, int width, int height) const;

    int width() const { return width_; }
    int height() const { return height_; }
    GLuint id() const { return framebuffer_; }
    // To draw the picture with a shader, for example enlarged. Filter nearest, clamped to the edge.
    GLuint color_texture() const { return color_; }

private:
    explicit Frame(const Api& api) : api_(api) {}

    const Api& api_;
    GLuint framebuffer_ = 0;
    GLuint color_ = 0;  // texture
    GLuint depth_ = 0;  // renderbuffer
    int width_ = 0;
    int height_ = 0;
};

}  // namespace re::gl
