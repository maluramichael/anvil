// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// re/system_font.h on Windows: GDI finds the font and draws it (XP and up).
#include <windows.h>

#include <vector>

#include "../win_text.h"
#include "re/system_font.h"

namespace re {

struct SystemFont::Face {
    HDC dc = nullptr;
    HFONT font = nullptr;
    HGDIOBJ previous = nullptr;
    int ascent = 0;
    int line_height = 0;

    Face() = default;
    Face(const Face&) = delete;
    Face& operator=(const Face&) = delete;
    ~Face() {
        if (font) {
            SelectObject(dc, previous);
            DeleteObject(font);
        }
        if (dc) DeleteDC(dc);
    }

    // Selects a font into the DC and reads its metrics. A missing family gives a sans serif one (FF_SWISS).
    bool select(LOGFONTW& wanted, TEXTMETRICW& metrics) {
        HFONT made = CreateFontIndirectW(&wanted);
        if (!made) return false;
        const HGDIOBJ old = SelectObject(dc, made);
        if (font)
            DeleteObject(font);
        else
            previous = old;
        font = made;
        return GetTextMetricsW(dc, &metrics) != 0;
    }
};

SystemFont::SystemFont(const std::string& family_utf8, int height, const FontOptions& options)
    : face_(std::make_unique<Face>()) {
    if (height <= 0) return;
    face_->dc = CreateCompatibleDC(nullptr);
    if (!face_->dc) return;
    LOGFONTW wanted = {};
    // GDI's two meanings of a height: positive is the cell of a line, negative the size of the characters.
    wanted.lfHeight = options.height_mode == FontHeight::Cell ? height : -height;
    wanted.lfWeight = options.bold ? FW_BOLD : FW_NORMAL;
    wanted.lfCharSet = DEFAULT_CHARSET;
    wanted.lfQuality = ANTIALIASED_QUALITY;  // not ClearType: one coverage value per pixel
    wanted.lfPitchAndFamily = DEFAULT_PITCH | FF_SWISS;
    detail::widen(family_utf8).copy(wanted.lfFaceName, LF_FACESIZE - 1);
    TEXTMETRICW metrics = {};
    if (!face_->select(wanted, metrics)) return;
    if (options.semi_condensed) {
        // ponytail: GDI asks for no width class, the glyphs are squeezed to 7/8 (the step of "semi condensed").
        wanted.lfWidth = metrics.tmAveCharWidth * 7 / 8;
        if (!face_->select(wanted, metrics)) return;
    }
    face_->ascent = metrics.tmAscent;
    face_->line_height =
        options.height_mode == FontHeight::Cell ? height : metrics.tmHeight + metrics.tmExternalLeading;
}

SystemFont::~SystemFont() = default;
SystemFont::SystemFont(SystemFont&&) noexcept = default;
SystemFont& SystemFont::operator=(SystemFont&&) noexcept = default;

bool SystemFont::ok() const {
    return face_->line_height > 0;
}

int SystemFont::width(std::string_view utf8) const {
    if (!ok()) return 0;
    const std::wstring text = detail::widen(std::string(utf8));
    SIZE size = {};
    GetTextExtentPoint32W(face_->dc, text.c_str(), static_cast<int>(text.size()), &size);
    return size.cx;
}

int SystemFont::ascent() const {
    return face_->ascent;
}

int SystemFont::line_height() const {
    return face_->line_height;
}

void SystemFont::draw(std::string_view utf8, const PutPixel& put) const {
    const int right = width(utf8);
    if (right <= 0) return;
    const std::wstring text = detail::widen(std::string(utf8));
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = right;
    info.bmiHeader.biHeight = -face_->line_height;  // the top row first
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const HBITMAP bitmap = CreateDIBSection(face_->dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) return;
    const HGDIOBJ previous = SelectObject(face_->dc, bitmap);  // black: a new section is zeroed
    SetBkMode(face_->dc, TRANSPARENT);
    SetTextColor(face_->dc, RGB(255, 255, 255));
    TextOutW(face_->dc, 0, 0, text.c_str(), static_cast<int>(text.size()));
    GdiFlush();
    const auto* pixels = static_cast<const DWORD*>(bits);
    for (int y = 0; y < face_->line_height; ++y)
        for (int x = 0; x < right; ++x) {
            const auto covered = static_cast<uint8_t>(pixels[y * right + x] >> 8);  // white on black: any channel
            if (covered) put(x, y - face_->ascent, covered);
        }
    SelectObject(face_->dc, previous);
    DeleteObject(bitmap);
}

}  // namespace re
