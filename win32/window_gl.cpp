// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The OpenGL context of re/win32/window.h. opengl32.dll is loaded at run time: a program without an OpenGL window does
// not need it, and it is not in the import table.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

#include "re/win32/window.h"

namespace re::win32 {
namespace {

// Values of WGL_ARB_create_context and WGL_ARB_create_context_profile.
constexpr int kContextMajorVersion = 0x2091;
constexpr int kContextMinorVersion = 0x2092;
constexpr int kContextProfileMask = 0x9126;
constexpr int kContextCoreProfile = 0x0001;
constexpr unsigned kGlVersion = 0x1F02;  // GL_VERSION

struct Wgl {
    HMODULE dll = nullptr;
    HGLRC(WINAPI* create_context)(HDC) = nullptr;
    BOOL(WINAPI* delete_context)(HGLRC) = nullptr;
    BOOL(WINAPI* make_current)(HDC, HGLRC) = nullptr;
    PROC(WINAPI* proc_address)(LPCSTR) = nullptr;

    template <class Function>
    bool load(Function& out, const char* name) const {
        // Through void*: the compiler warns about a cast between function types.
        void* const address = reinterpret_cast<void*>(GetProcAddress(dll, name));
        out = reinterpret_cast<Function>(address);
        return out != nullptr;
    }
    // The DLL stays loaded until the program ends.
    bool open() {
        if (!dll) dll = LoadLibraryW(L"opengl32.dll");
        return dll && load(create_context, "wglCreateContext") && load(delete_context, "wglDeleteContext") &&
               load(make_current, "wglMakeCurrent") && load(proc_address, "wglGetProcAddress");
    }
};

Wgl wgl;

[[noreturn]] void fail(const std::string& reason) {
    throw std::runtime_error("Could not create the OpenGL context: " + reason);
}

[[noreturn]] void fail_with_error(const std::string& reason) {
    fail(reason + " (error " + std::to_string(GetLastError()) + ")");
}

void set_pixel_format(HDC dc, const GlConfig& gl) {
    PIXELFORMATDESCRIPTOR format = {};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 32;
    format.cDepthBits = BYTE(gl.depth_bits);
    format.cStencilBits = BYTE(gl.stencil_bits);
    const int index = ChoosePixelFormat(dc, &format);
    if (index == 0 || !SetPixelFormat(dc, index, &format)) fail_with_error("no pixel format");
}

// GL_VERSION of the current context, "1.1.0" for the software renderer of Windows.
std::string version_text() {
    using GetString = const unsigned char*(WINAPI*)(unsigned);
    const auto get_string = reinterpret_cast<GetString>(Window::gl_proc("glGetString"));
    const unsigned char* text = get_string ? get_string(kGlVersion) : nullptr;
    return text ? reinterpret_cast<const char*>(text) : "none";
}

bool at_least(const std::string& version, int major, int minor) {
    int have_major = 0, have_minor = 0;
    if (std::sscanf(version.c_str(), "%d.%d", &have_major, &have_minor) != 2) return false;
    return have_major > major || (have_major == major && have_minor >= minor);
}

}  // namespace

void Window::create_gl(const GlConfig& gl) {
    if (!wgl.open()) fail("opengl32.dll is missing or damaged");
    const HDC dc = GetDC(handle_);
    if (!dc) fail("no device context");
    gl_dc_ = dc;
    set_pixel_format(dc, gl);
    const HGLRC first = wgl.create_context(dc);
    if (!first) fail_with_error("the driver refuses");
    gl_context_ = first;
    make_current();

    const std::string wanted = std::to_string(gl.major) + "." + std::to_string(gl.minor) + (gl.core ? " core" : "");
    const std::string newest = version_text();
    if (gl.core) {
        // The function comes from the driver, which answers only while a context is current.
        using CreateContext = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
        const auto create = reinterpret_cast<CreateContext>(gl_proc("wglCreateContextAttribsARB"));
        const int attributes[] = {kContextMajorVersion, gl.major, kContextMinorVersion, gl.minor, kContextProfileMask,
                                  kContextCoreProfile,  0};
        const HGLRC core = create ? create(dc, nullptr, attributes) : nullptr;
        if (!core) fail(wanted + " needed, the driver gives " + newest);
        gl_context_ = core;
        wgl.delete_context(first);
        make_current();
    }
    const std::string version = version_text();
    if (!at_least(version, gl.major, gl.minor)) fail(wanted + " needed, the driver gives " + version);
    set_vsync(gl.vsync);
}

void Window::destroy_gl() {
    if (gl_context_) wgl.delete_context(static_cast<HGLRC>(gl_context_));  // no longer current on this thread then
    gl_context_ = nullptr;
}

void Window::swap() {
    if (!gl_context_) throw std::logic_error("swap() in a window without OpenGL, use present()");
    if (IsWindowVisible(handle_)) SwapBuffers(static_cast<HDC>(gl_dc_));
}

void Window::make_current() {
    if (!gl_context_) throw std::logic_error("make_current() in a window without OpenGL");
    if (!wgl.make_current(static_cast<HDC>(gl_dc_), static_cast<HGLRC>(gl_context_)))
        throw std::runtime_error("OpenGL context: error " + std::to_string(GetLastError()));
}

bool Window::set_vsync(bool on) {
    if (!gl_context_) throw std::logic_error("set_vsync() in a window without OpenGL");
    using SwapInterval = BOOL(WINAPI*)(int);
    const auto swap_interval = reinterpret_cast<SwapInterval>(gl_proc("wglSwapIntervalEXT"));
    const bool ok = swap_interval && swap_interval(on && !background_ ? 1 : 0);
    return ok || background_;
}

void* Window::gl_proc(const char* name) {
    if (!wgl.open()) return nullptr;
    // The driver knows what came after OpenGL 1.1, the DLL the rest. Some drivers answer 1, 2, 3 or -1 for "no".
    void* const address = reinterpret_cast<void*>(wgl.proc_address(name));
    const auto value = reinterpret_cast<std::intptr_t>(address);
    if (value < -1 || value > 3) return address;
    return reinterpret_cast<void*>(GetProcAddress(wgl.dll, name));
}

}  // namespace re::win32
