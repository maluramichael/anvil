// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Shows a finished software picture with Direct3D 9 (Windows XP and up): the graphics card scales it, and the picture
// changes with the screen (vertical sync). d3d9.dll is loaded at run time, a program starts on a system without it and
// imports nothing from it. Does not include <windows.h>.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace re::win32 {

struct D3d9PresentOptions {
    // Wait for the screen in present(). Off for a run in the background, it would only slow it down.
    bool vsync = true;
    bool integer_scale = false;  // enlarge by whole factors (otherwise fit)
    bool blur_borders = false;   // blurred borders (otherwise black)
    bool smooth = false;         // blend neighbouring pixels of the picture (otherwise hard edges)
    int zoom = 0;                // automatic or fixed whole factor (see re::fit_view)
};

// For a window without OpenGL, in window mode or borderless; it never changes the display mode. Create, use and destroy
// it on the thread of the window and before the window goes. While ok() is false the game shows its picture another
// way, with re::win32::Window::present():
//   if (!d3d9.ok()) window.present(argb, w, h); else d3d9.present(argb, w, h);
class D3d9Presenter {
public:
    // hwnd: a HWND. Never throws, the log says which graphics card shows the picture or why none does.
    explicit D3d9Presenter(void* hwnd, const D3d9PresentOptions& options = {});
    ~D3d9Presenter();
    D3d9Presenter(const D3d9Presenter&) = delete;
    D3d9Presenter& operator=(const D3d9Presenter&) = delete;

    // Whether there is a device. false from the start without DirectX 9 or a driver (remote session), later after an
    // error that waiting does not cure; then it stays false. A lost device is no such error.
    bool ok() const;
    // Shows a picture of w x h pixels, 0xAARRGGBB (alpha is ignored), rows w * 4 bytes apart, where re::fit_view()
    // puts it in the client area. overlay (may be null): 0xAARRGGBB with straight alpha, blended over everything pixel
    // by pixel from the top left corner, so normally as large as the client area. Windows does not keep the picture: a
    // window that does not call this every frame calls it again when it has to paint.
    // false: nothing was shown. Either the window has no area (minimised) or the device is lost (screen locked, another
    // program in full screen): call it again with the next frame. Or ok() is false now.
    // NOLINTNEXTLINE(readability-function-size): two pictures with their sizes.
    bool present(const std::uint32_t* argb, int w, int h, const std::uint32_t* overlay = nullptr, int overlay_w = 0,
                 int overlay_h = 0);
    // Counts from the next present().
    void set_options(const D3d9PresentOptions& options);
    // The client area as it was shown last, 0xFFRRGGBB, for tests and screenshots. false: there is none, the arguments
    // stay as they are.
    bool read_back(std::vector<std::uint32_t>* argb, int* w, int* h);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace re::win32
