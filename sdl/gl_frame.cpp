// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/gl/frame.h"

#include <stdexcept>
#include <string>

namespace re::gl {

// The private constructor is done first: when the rest throws, the destructor cleans up.
Frame::Frame(const Api& api, int width, int height) : Frame(api) {
    api_.glGenFramebuffers(1, &framebuffer_);
    api_.glGenTextures(1, &color_);
    api_.glGenRenderbuffers(1, &depth_);
    resize(width, height);
}

Frame::~Frame() {
    api_.glDeleteFramebuffers(1, &framebuffer_);
    api_.glDeleteTextures(1, &color_);
    api_.glDeleteRenderbuffers(1, &depth_);
}

void Frame::resize(int width, int height) {
    if (width <= 0 || height <= 0) throw std::invalid_argument("Frame without a size");
    if (width == width_ && height == height_) return;
    width_ = height_ = 0;  // stays so if the driver refuses, the next resize tries again

    api_.glBindTexture(GL_TEXTURE_2D, color_);
    api_.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GLint(GL_NEAREST));
    api_.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GLint(GL_NEAREST));
    api_.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GLint(GL_CLAMP_TO_EDGE));
    api_.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GLint(GL_CLAMP_TO_EDGE));
    api_.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    api_.glTexImage2D(GL_TEXTURE_2D, 0, GLint(GL_RGBA8), width, height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV,
                      nullptr);
    api_.glBindTexture(GL_TEXTURE_2D, 0);
    api_.glBindRenderbuffer(GL_RENDERBUFFER, depth_);
    api_.glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    api_.glBindRenderbuffer(GL_RENDERBUFFER, 0);

    api_.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    api_.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_, 0);
    api_.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
    const std::string size = std::to_string(width) + "x" + std::to_string(height);
    api_.check("frame of " + size);
    const GLenum status = api_.glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("OpenGL, frame of " + size + ": framebuffer status " + std::to_string(status));
    width_ = width;
    height_ = height;
}

void Frame::bind() const {
    api_.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    api_.glViewport(0, 0, width_, height_);
    api_.glDisable(GL_SCISSOR_TEST);
}

std::vector<uint32_t> Frame::read() const {
    std::vector<uint32_t> pixels(size_t(width_) * size_t(height_));
    GLint reading = 0;
    api_.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &reading);
    api_.glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer_);
    api_.glReadPixels(0, 0, width_, height_, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, pixels.data());
    api_.glBindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(reading));
    return pixels;
}

void Frame::copy_to(GLuint framebuffer, int width, int height) const {
    api_.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    api_.glDisable(GL_SCISSOR_TEST);  // it would cut the copy too
    if (width != width_ || height != height_) {
        api_.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        api_.glClearColor(0, 0, 0, 1);
        api_.glClear(GL_COLOR_BUFFER_BIT);
    }
    const int left = (width - width_) / 2;
    const int top = height - (height - height_) / 2;  // OpenGL counts the rows of a window from below
    api_.glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer_);
    api_.glBlitFramebuffer(0, 0, width_, height_, left, top, left + width_, top - height_, GL_COLOR_BUFFER_BIT,
                           GL_NEAREST);
    api_.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
}

void Frame::show(re::sdl::Window& window) const {
    if (window.background()) return;
    copy_to(0, window.width(), window.height());
    window.swap();
}

}  // namespace re::gl
