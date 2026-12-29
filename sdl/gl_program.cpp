// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/gl/program.h"

#include <stdexcept>
#include <string>

namespace re::gl {
namespace {

// Pixel centres of Direct3D 9 lie at whole numbers, those of OpenGL at .5: half a pixel is 1 / size in clip space.
constexpr const char* kVertexPrelude = R"(
vec4 re_from_d3d_clip(vec4 clip, vec2 target_size) {
    return vec4(vec2(clip.x, -clip.y) + clip.w / target_size, 2.0 * clip.z - clip.w, clip.w);
}
vec4 re_from_d3d_pixel(vec2 pixel, float z, vec2 target_size) {
    return vec4((pixel + 0.5) / target_size * 2.0 - 1.0, 2.0 * z - 1.0, 1.0);
}
vec4 re_from_d3d_color(vec4 color) {
    return color.bgra;
}
)";

// Shader object that only lives until the program is linked.
class Shader {
public:
    Shader(const Api& api, GLenum type) : api_(api), id_(api.glCreateShader(type)) {}
    ~Shader() { api_.glDeleteShader(id_); }
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    GLuint id() const { return id_; }

private:
    const Api& api_;
    GLuint id_;
};

using GetValue = void(RE_GL_CALL*)(GLuint id, GLenum pname, GLint* params);
using GetLog = void(RE_GL_CALL*)(GLuint id, GLsizei max_length, GLsizei* length, GLchar* log);

std::string driver_text(GLuint id, GetValue get_value, GetLog get_log) {
    GLint length = 0;  // with the 0 at the end
    get_value(id, GL_INFO_LOG_LENGTH, &length);
    if (length <= 1) return "the driver gives no reason";
    std::string text(size_t(length), '\0');
    GLsizei written = 0;
    get_log(id, length, &written, &text[0]);
    text.resize(size_t(written));
    return text;
}

void compile(const Api& api, const Shader& shader, const std::string& what, const char* prelude,
             const std::string& source) {
    const std::string text = std::string("#version 330 core\n") + prelude + "#line 1\n" + source + "\n";
    const char* start = text.c_str();
    const GLint length = GLint(text.size());
    api.glShaderSource(shader.id(), 1, &start, &length);
    api.glCompileShader(shader.id());
    GLint ok = 0;
    api.glGetShaderiv(shader.id(), GL_COMPILE_STATUS, &ok);
    if (!ok)
        throw std::runtime_error(what + " does not compile:\n" +
                                 driver_text(shader.id(), api.glGetShaderiv, api.glGetShaderInfoLog));
}

}  // namespace

// The private constructor is done first: when the rest throws, the destructor cleans up.
Program::Program(const Api& api, const std::string& name, const std::string& vertex, const std::string& fragment)
    : Program(api) {
    const Shader vertex_shader(api_, GL_VERTEX_SHADER);
    const Shader fragment_shader(api_, GL_FRAGMENT_SHADER);
    compile(api_, vertex_shader, "Vertex shader " + name, kVertexPrelude, vertex);
    compile(api_, fragment_shader, "Fragment shader " + name, "", fragment);
    id_ = api_.glCreateProgram();
    api_.glAttachShader(id_, vertex_shader.id());
    api_.glAttachShader(id_, fragment_shader.id());
    api_.glLinkProgram(id_);
    api_.glDetachShader(id_, vertex_shader.id());
    api_.glDetachShader(id_, fragment_shader.id());
    GLint ok = 0;
    api_.glGetProgramiv(id_, GL_LINK_STATUS, &ok);
    if (!ok)
        throw std::runtime_error("Shader program " + name + " does not link:\n" +
                                 driver_text(id_, api_.glGetProgramiv, api_.glGetProgramInfoLog));
}

Program::~Program() {
    api_.glDeleteProgram(id_);  // 0 is ignored
}

void Program::use() const {
    api_.glUseProgram(id_);
}

GLint Program::uniform(const char* name) const {
    return api_.glGetUniformLocation(id_, name);
}

bool Program::bind_block(const char* name, GLuint binding) const {
    const GLuint index = api_.glGetUniformBlockIndex(id_, name);
    if (index == GL_INVALID_INDEX) return false;
    api_.glUniformBlockBinding(id_, index, binding);
    return true;
}

}  // namespace re::gl
