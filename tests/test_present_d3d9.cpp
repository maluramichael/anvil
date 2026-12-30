// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Software picture through Direct3D 9. The windows are never shown. A machine without a device (remote session, CI)
// says "no device" and the drawing cases pass there.
#include <windows.h>

#include <d3d9.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "d3d9_calls.h"
#include "re/test.h"
#include "re/viewport.h"
#include "re/win32/present_d3d9.h"
#include "re/win32/window.h"

using re::test::check;
using re::win32::D3d9Calls;
using re::win32::D3d9Presenter;
using re::win32::D3d9PresentOptions;
using re::win32::Window;

namespace {

constexpr std::uint32_t kBlack = 0xFF000000, kRed = 0xFFFF0000, kGreen = 0xFF00FF00, kBlue = 0xFF0000FF,
                        kWhite = 0xFFFFFFFF;

// 4 x 4 pixels, a colour in each quarter. The alpha of the picture does not count.
const std::vector<std::uint32_t> kPicture = {
    0x00FF0000, 0x00FF0000, kGreen, kGreen, kRed,  kRed,  kGreen, kGreen,  //
    kBlue,      kBlue,      kWhite, kWhite, kBlue, kBlue, kWhite, kWhite,
};

struct Shown {
    std::vector<std::uint32_t> pixels;
    int w = 0, h = 0;
    std::uint32_t at(int x, int y) const { return pixels[std::size_t(y) * std::size_t(w) + std::size_t(x)]; }
};

// 320 x 257: the picture has the factor 64.25, so a whole factor leaves a line at the bottom free. The odd height puts
// the pixel in the middle exactly between two of the picture.
class HiddenWindow : public Window {
public:
    HiddenWindow() : Window("anvil test", 320, 257, never_shown()) {}

private:
    static re::WindowOptions never_shown() {
        re::WindowOptions options;
        options.visible = false;
        return options;
    }
};

D3d9PresentOptions without_vsync() {
    D3d9PresentOptions options;
    options.vsync = false;
    return options;
}

bool has_device(const D3d9Presenter& presenter) {
    if (!presenter.ok()) std::printf("  no device\n");
    return presenter.ok();
}

bool show(D3d9Presenter& presenter) {
    return presenter.present(kPicture.data(), 4, 4);
}

Shown read(D3d9Presenter& presenter) {
    Shown shown;
    check(presenter.read_back(&shown.pixels, &shown.w, &shown.h), "the picture is read back");
    check(shown.pixels.size() == std::size_t(shown.w) * std::size_t(shown.h) && shown.w > 0, "it has a size");
    return shown;
}

// Every pixel of the square picture is where re/viewport.h puts it, with black around it.
void check_exact(D3d9Presenter& presenter, const std::vector<std::uint32_t>& picture, int size, bool integer,
                 const std::string& what) {
    const Shown shown = read(presenter);
    const re::ViewRect r = re::fit_view(size, size, shown.w, shown.h, integer);
    int wrong = 0;
    for (int py = 0; py < shown.h; ++py) {
        for (int px = 0; px < shown.w; ++px) {
            std::uint32_t want = kBlack;
            if (px >= r.x && py >= r.y && px < r.x + r.w && py < r.y + r.h) {
                int x = 0, y = 0;
                re::window_to_image(r, size, size, px, py, x, y);
                want = picture[std::size_t(y) * std::size_t(size) + std::size_t(x)] | 0xFF000000;
            }
            wrong += shown.at(px, py) != want;
        }
    }
    check(wrong == 0, what + ": " + std::to_string(wrong) + " wrong pixels");
}

// Takes the place of the calls that tell about the device.
class ScriptedCalls {
public:
    ScriptedCalls() : before_(re::win32::exchange_d3d9_calls({nullptr, nullptr, nullptr})) {
        real = before_;
        state = reset = D3D_OK;
        resets = 0;
        re::win32::exchange_d3d9_calls({before_.create, scripted_state, scripted_reset});
    }
    ~ScriptedCalls() { re::win32::exchange_d3d9_calls(before_); }
    ScriptedCalls(const ScriptedCalls&) = delete;
    ScriptedCalls& operator=(const ScriptedCalls&) = delete;

    static inline HRESULT state = D3D_OK, reset = D3D_OK;
    static inline int resets = 0;

private:
    static HRESULT scripted_state(IDirect3DDevice9*) { return state; }
    static HRESULT scripted_reset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
        ++resets;
        if (FAILED(reset)) return reset;
        const HRESULT hr = real.reset(device, parameters);
        if (SUCCEEDED(hr)) state = D3D_OK;
        return hr;
    }

    static inline D3d9Calls real = {};
    D3d9Calls before_;
};

}  // namespace

RE_TEST(present_d3d9_picture) {
    const HiddenWindow window;
    D3d9Presenter presenter(window.handle(), without_vsync());
    if (!has_device(presenter)) return;

    std::vector<std::uint32_t> nothing;
    int w = -1, h = -1;
    check(!presenter.read_back(&nothing, &w, &h) && w == -1, "nothing to read before the first picture");
    check(!presenter.present(nullptr, 4, 4) && !presenter.present(kPicture.data(), 0, 4), "no picture, nothing shown");

    check(show(presenter), "shown");
    check_exact(presenter, kPicture, 4, false, "fitted");
    const Shown shown = read(presenter);
    const re::ViewRect r = re::fit_view(4, 4, shown.w, shown.h, false);
    check(shown.at(r.x, 0) == kRed && shown.at(r.x + r.w - 1, 0) == kGreen && shown.at(r.x, shown.h - 1) == kBlue &&
              shown.at(r.x + r.w - 1, shown.h - 1) == kWhite,
          "the corners have the colours of the picture");

    // A picture of another size: the texture is made anew.
    const std::vector<std::uint32_t> wide(std::size_t(7) * 3, kBlue);
    check(presenter.present(wide.data(), 7, 3) && read(presenter).at(160, 128) == kBlue, "another picture");
}

RE_TEST(present_d3d9_options) {
    const HiddenWindow window;
    D3d9Presenter presenter(window.handle());  // with vertical sync
    if (!has_device(presenter)) return;
    check(show(presenter), "shown with vertical sync");

    D3d9PresentOptions options = without_vsync();
    options.integer_scale = true;
    presenter.set_options(options);
    // Factor 8, every pixel has another colour. Not 64 with the small picture: the device of the CI machines finds the
    // edge of a texel less exactly than to 1/128, half a window pixel there.
    std::vector<std::uint32_t> fine(std::size_t(32) * 32);
    for (std::size_t i = 0; i < fine.size(); ++i) fine[i] = std::uint32_t(i * 0x1F3D5B + 0x204060);
    check(presenter.present(fine.data(), 32, 32), "shown with a whole factor");
    check_exact(presenter, fine, 32, true, "whole factor");
    check(read(presenter).at(160, 256) == kBlack, "a whole factor leaves the last line free");

    options.blur_borders = true;
    presenter.set_options(options);
    check(show(presenter), "shown with blurred borders");
    Shown shown = read(presenter);
    std::vector<std::uint32_t> backdrop;
    re::make_backdrop(kPicture.data(), 4, 4, shown.w, shown.h, backdrop);
    int worst = 0;
    for (int y = 0; y < shown.h; ++y) {
        for (int shift = 0; shift < 24; shift += 8) {
            const int got = int(shown.at(5, y) >> shift & 0xFF);
            const int want = int(backdrop[std::size_t(y) * std::size_t(shown.w) + 5] >> shift & 0xFF);
            worst = got - want > worst ? got - want : want - got > worst ? want - got : worst;
        }
    }
    check(worst <= 2 && shown.at(5, 5) != kBlack, "borders as make_backdrop(), off by " + std::to_string(worst));

    options.smooth = true;
    presenter.set_options(options);
    check(show(presenter), "shown smoothly");
    shown = read(presenter);
    const std::uint32_t between = shown.at(160, 10);
    check(between != kRed && between != kGreen && shown.at(40, 10) == kRed, "colours blend only where they meet");
}

RE_TEST(present_d3d9_overlay) {
    const HiddenWindow window;
    D3d9Presenter presenter(window.handle(), without_vsync());
    if (!has_device(presenter)) return;
    check(show(presenter), "shown");
    const Shown before = read(presenter);

    std::vector<std::uint32_t> overlay(before.pixels.size(), 0x00FFFFFF);  // white, but transparent
    const auto over = [&](int x, int y) -> std::uint32_t& {
        return overlay[std::size_t(y) * std::size_t(before.w) + std::size_t(x)];
    };
    over(0, 0) = 0xFF123456;     // over the border
    over(100, 50) = 0xFF654321;  // over red
    over(101, 50) = 0x800000FF;  // half blue over red
    check(presenter.present(kPicture.data(), 4, 4, overlay.data(), before.w, before.h), "shown with an overlay");
    const Shown after = read(presenter);
    check(after.at(0, 0) == 0xFF123456 && after.at(100, 50) == 0xFF654321, "alpha 255 wins");
    const int red = int(after.at(101, 50) >> 16 & 0xFF), blue = int(after.at(101, 50) & 0xFF);
    check(red >= 126 && red <= 129 && blue >= 126 && blue <= 129, "alpha 128 is half of both");
    int changed = 0;
    for (std::size_t i = 0; i < after.pixels.size(); ++i) changed += after.pixels[i] != before.pixels[i];
    check(changed == 3, "alpha 0 changes nothing: " + std::to_string(changed) + " pixels changed");

    check(show(presenter) && read(presenter).pixels == before.pixels, "gone without the overlay");
}

RE_TEST(present_d3d9_resized) {
    const HiddenWindow window;
    D3d9Presenter presenter(window.handle(), without_vsync());
    if (!has_device(presenter)) return;
    check(show(presenter), "shown");
    SetWindowPos(window.handle(), nullptr, 0, 0, 500, 400, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT client = {};
    GetClientRect(window.handle(), &client);
    check(show(presenter), "shown in the new size");
    const Shown shown = read(presenter);
    check(shown.w == client.right && shown.h == client.bottom && shown.w != 320, "the picture has the new size");
    check_exact(presenter, kPicture, 4, false, "new size");
}

RE_TEST(present_d3d9_lost_device) {
    const HiddenWindow window;
    const ScriptedCalls calls;
    D3d9Presenter presenter(window.handle(), without_vsync());
    if (!has_device(presenter)) return;
    check(show(presenter) && ScriptedCalls::resets == 0, "shown without a reset");

    ScriptedCalls::state = D3DERR_DEVICELOST;
    check(!show(presenter) && !show(presenter), "nothing is shown while the device is lost");
    check(presenter.ok() && ScriptedCalls::resets == 0, "it waits");

    ScriptedCalls::state = D3DERR_DEVICENOTRESET;
    ScriptedCalls::reset = D3DERR_DEVICELOST;
    check(!show(presenter) && presenter.ok() && ScriptedCalls::resets == 1, "lost again during the reset");
    std::vector<std::uint32_t> pixels;
    int w = 0, h = 0;
    check(!presenter.read_back(&pixels, &w, &h), "the old picture is gone");

    ScriptedCalls::reset = D3D_OK;
    check(show(presenter) && ScriptedCalls::resets == 2, "the device is back");
    check_exact(presenter, kPicture, 4, false, "after the reset");
    check(show(presenter) && ScriptedCalls::resets == 2, "one reset is enough");
}

RE_TEST(present_d3d9_gives_up) {
    const HiddenWindow window;
    const ScriptedCalls calls;
    D3d9Presenter presenter(window.handle(), without_vsync());
    if (!has_device(presenter)) return;
    ScriptedCalls::state = D3DERR_DEVICENOTRESET;
    ScriptedCalls::reset = D3DERR_OUTOFVIDEOMEMORY;
    check(!show(presenter) && !presenter.ok(), "an error that stays: the game takes another way");
    ScriptedCalls::state = ScriptedCalls::reset = D3D_OK;
    check(!show(presenter) && !presenter.ok(), "it stays that way");
}

RE_TEST(present_d3d9_missing) {
    const HiddenWindow window;
    const D3d9Calls before = re::win32::exchange_d3d9_calls({nullptr, nullptr, nullptr});
    re::win32::exchange_d3d9_calls({[]() -> IDirect3D9* { return nullptr; }, before.state, before.reset});
    D3d9Presenter presenter(window.handle());
    re::win32::exchange_d3d9_calls(before);
    std::vector<std::uint32_t> pixels;
    int w = 0, h = 0;
    check(!presenter.ok() && !show(presenter) && !presenter.read_back(&pixels, &w, &h), "no DirectX 9: no crash");
}
