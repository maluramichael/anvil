// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "gdi_picture.h"

#include <memory>
#include <type_traits>

#include "re/perf.h"
#include "re/viewport.h"

namespace re::win32 {
namespace {

struct DeleteGdi {
    void operator()(HBITMAP bitmap) const { DeleteObject(bitmap); }
    void operator()(HDC dc) const { DeleteDC(dc); }
};
using Bitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, DeleteGdi>;
using MemoryDc = std::unique_ptr<std::remove_pointer_t<HDC>, DeleteGdi>;

BITMAPINFO top_down(int width, int height) {
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    return info;
}

void stretch(HDC dc, const Picture& from, const re::ViewRect& to) {
    const BITMAPINFO info = top_down(from.width, from.height);
    StretchDIBits(dc, to.x, to.y, to.w, to.h, 0, 0, from.width, from.height, from.pixels, &info, DIB_RGB_COLORS,
                  SRCCOPY);
}

// backdrop without pixels: black borders.
void draw_layers(HDC dc, const Picture& picture, const Picture& backdrop, const View& view) {
    const re::ViewRect r =
        re::fit_view(picture.width, picture.height, view.width, view.height, view.integer, view.zoom);
    const int saved = SaveDC(dc);
    SetStretchBltMode(dc, COLORONCOLOR);
    stretch(dc, picture, r);
    ExcludeClipRect(dc, r.x, r.y, r.x + r.w, r.y + r.h);
    if (backdrop.pixels)
        stretch(dc, backdrop, {0, 0, view.width, view.height});
    else
        PatBlt(dc, 0, 0, view.width, view.height, BLACKNESS);
    RestoreDC(dc, saved);
}

}  // namespace

void draw_picture(HDC dc, const Picture& picture, const View& view, const re::perf::Image* panel,
                  std::vector<std::uint32_t>& backdrop) {
    Picture behind;
    const re::ViewRect r =
        re::fit_view(picture.width, picture.height, view.width, view.height, view.integer, view.zoom);
    const bool borders = r.x > 0 || r.y > 0 || r.x + r.w < view.width || r.y + r.h < view.height;
    if (borders && view.blur_borders) {
        // A quarter of the resolution is enough, it is blurred anyway.
        behind = {nullptr, (view.width + 3) / 4, (view.height + 3) / 4};
        re::make_backdrop(picture.pixels, picture.width, picture.height, behind.width, behind.height, backdrop);
        behind.pixels = backdrop.data();
    }
    if (!panel) return draw_layers(dc, picture, behind, view);

    const int w = panel->width * panel->scale, h = panel->height * panel->scale;
    const BITMAPINFO info = top_down(w, h);
    void* bits = nullptr;
    const MemoryDc memory(CreateCompatibleDC(dc));
    const Bitmap patch(CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    if (!memory || !patch) return draw_layers(dc, picture, behind, view);  // the game goes on without the panel

    const HGDIOBJ before = SelectObject(memory.get(), patch.get());
    SetViewportOrgEx(memory.get(), -panel->x, -panel->y, nullptr);
    draw_layers(memory.get(), picture, behind, view);
    GdiFlush();  // before the program touches the bits itself
    re::perf::Image at_origin = *panel;
    at_origin.x = at_origin.y = 0;
    re::perf::blend(at_origin, static_cast<std::uint32_t*>(bits), w, h, w);
    SetViewportOrgEx(memory.get(), 0, 0, nullptr);

    BitBlt(dc, panel->x, panel->y, w, h, memory.get(), 0, 0, SRCCOPY);
    const int saved = SaveDC(dc);
    ExcludeClipRect(dc, panel->x, panel->y, panel->x + w, panel->y + h);
    draw_layers(dc, picture, behind, view);
    RestoreDC(dc, saved);
    SelectObject(memory.get(), before);
}

}  // namespace re::win32
