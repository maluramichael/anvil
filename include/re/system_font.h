// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Text in a font of the system: the family is looked up by name, the glyphs come out as coverage, pixel by pixel.
// Windows: GDI. macOS: Core Text. Linux: fontconfig and FreeType. Target anvil::text (-DANVIL_TEXT=ON). No layout
// beyond one line, no colour fonts. Use the fonts from one thread. fontconfig leaks a little itself: a program under
// LeakSanitizer suppresses "leak:libfontconfig".
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace re {

// Pixels: the nominal pixel size. Cell: the height of a line, as GDI counts it.
enum class FontHeight { Pixels, Cell };

struct FontOptions {
    bool bold = false;
    bool semi_condensed = false;
    FontHeight height_mode = FontHeight::Pixels;
};

// One covered pixel, coverage 1 to 255.
using PutPixel = std::function<void(int x, int y, uint8_t coverage)>;

class SystemFont {
public:
    // A missing family still gives a font (the system substitutes one).
    SystemFont(const std::string& family_utf8, int height, const FontOptions& options = {});
    ~SystemFont();
    SystemFont(SystemFont&&) noexcept;
    SystemFont& operator=(SystemFont&&) noexcept;

    // false without any font or with a height of 0 or less: all sizes are 0 then and draw() does nothing.
    bool ok() const;
    int width(std::string_view utf8) const;
    int ascent() const;       // from the top of a line to the baseline
    int line_height() const;  // FontHeight::Cell: the height given
    // The pen starts at x 0 on the baseline; y grows downwards, the baseline is y 0. Only pixels inside the line are
    // put: 0 <= x < width(utf8) and -ascent() <= y < line_height() - ascent(). A margin and the place of the baseline
    // in the picture are the business of the caller.
    void draw(std::string_view utf8, const PutPixel& put) const;

private:
    struct Face;
    std::unique_ptr<Face> face_;
};

}  // namespace re
