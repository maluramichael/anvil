// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Shader program from GLSL text, with the error text of the driver when it does not compile.
#pragma once
#include <string>

#include "re/gl/api.h"

namespace re::gl {

// Vertex and fragment shader linked to one program. The texts are GLSL 3.30 without a #version line, attributes name
// their place with layout(location = n). Line 1 in an error is line 1 of the text.
//
// The vertex shader can call these functions, which hide what Direct3D does differently. target_size is the size of the
// viewport in pixels. Both turn the picture upside down for the Frame, where row 0 is on top, and with it the winding:
// clockwise in Direct3D is counter-clockwise for glFrontFace.
//   vec4 re_from_d3d_clip(vec4 clip, vec2 target_size)            clip coordinates with z from 0 to w
//   vec4 re_from_d3d_pixel(vec2 pixel, float z, vec2 target_size) pixels from the top left (XYZRHW), pixel centres at
//                                                                 whole numbers
//   vec4 re_from_d3d_color(vec4 color)                            the four bytes of a D3DCOLOR, read as RGBA
class Program {
public:
    // name stands in the error text. Throws std::runtime_error with the text of the driver.
    Program(const Api& api, const std::string& name, const std::string& vertex, const std::string& fragment);
    ~Program();
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    void use() const;
    // -1 if the program has no such uniform or does not use it; the glUniform functions ignore -1.
    GLint uniform(const char* name) const;
    // Connects a uniform block with a binding point of glBindBufferBase. false if the program has no such block.
    bool bind_block(const char* name, GLuint binding) const;
    GLuint id() const { return id_; }

private:
    explicit Program(const Api& api) : api_(api) {}

    const Api& api_;
    GLuint id_ = 0;
};

}  // namespace re::gl
