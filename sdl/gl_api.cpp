// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/gl/api.h"

#include <cstdio>
#include <stdexcept>
#include <string>

namespace re::gl {
namespace {

constexpr int kNeededMajor = 3;
constexpr int kNeededMinor = 3;

std::string error_name(GLenum error) {
    switch (error) {
        case GL_INVALID_ENUM:
            return "GL_INVALID_ENUM";
        case GL_INVALID_VALUE:
            return "GL_INVALID_VALUE";
        case GL_INVALID_OPERATION:
            return "GL_INVALID_OPERATION";
        case GL_OUT_OF_MEMORY:
            return "GL_OUT_OF_MEMORY";
        case GL_INVALID_FRAMEBUFFER_OPERATION:
            return "GL_INVALID_FRAMEBUFFER_OPERATION";
        default: {
            char text[16] = {};
            std::snprintf(text, sizeof(text), "0x%x", unsigned(error));
            return text;
        }
    }
}

}  // namespace

Api::Api(Loader loader) {
    std::string missing;
// NOLINTBEGIN(bugprone-macro-parentheses): args is a parameter list, name a member.
#define RE_GL_LOAD(ret, name, args)                                \
    name = reinterpret_cast<ret(RE_GL_CALL*) args>(loader(#name)); \
    if (!name) missing += std::string(missing.empty() ? "" : ", ") + #name;
    // NOLINTEND(bugprone-macro-parentheses)
    RE_GL_FUNCTIONS(RE_GL_LOAD)
#undef RE_GL_LOAD
    if (!missing.empty()) throw std::runtime_error("OpenGL functions missing: " + missing);

    GLint major = 0, minor = 0;  // before 3.0 the driver does not know the question and leaves them at 0
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major > kNeededMajor || (major == kNeededMajor && minor >= kNeededMinor)) return;
    const GLubyte* version = glGetString(GL_VERSION);
    throw std::runtime_error("OpenGL 3.3 needed, the driver gives " +
                             (version ? std::string(reinterpret_cast<const char*>(version)) : "no context"));
}

void Api::check(const std::string& where) const {
    constexpr int kMostErrors = 8;  // a lost context can answer with an error for ever
    std::string errors;
    for (int i = 0; i < kMostErrors; ++i) {
        const GLenum error = glGetError();
        if (error == GL_NO_ERROR) break;
        errors += (errors.empty() ? "" : ", ") + error_name(error);
    }
    if (!errors.empty()) throw std::runtime_error("OpenGL, " + where + ": " + errors);
}

}  // namespace re::gl
