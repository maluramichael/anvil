// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// re/system_font.h on Linux: fontconfig finds the font, FreeType draws it.
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <type_traits>
#include <vector>

#include "re/system_font.h"
#include "re/utf8.h"

namespace re {
namespace {

struct FreeFace {
    void operator()(FT_Face face) const { FT_Done_Face(face); }
};
using FacePtr = std::unique_ptr<std::remove_pointer_t<FT_Face>, FreeFace>;

FT_Library library() {
    static FT_Library shared = [] {
        FT_Library made = nullptr;
        return FT_Init_FreeType(&made) == 0 ? made : nullptr;
    }();
    return shared;
}

// The font of the system that comes closest to the wanted name, nullptr if there is none at all.
FacePtr open_face(const std::string& family, const FontOptions& options) {
    if (!library()) return nullptr;
    FcPattern* wanted = FcPatternCreate();
    FcPatternAddString(wanted, FC_FAMILY, reinterpret_cast<const FcChar8*>(family.c_str()));
    FcPatternAddInteger(wanted, FC_WEIGHT, options.bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddBool(wanted, FC_SCALABLE, FcTrue);
    if (options.semi_condensed) FcPatternAddInteger(wanted, FC_WIDTH, FC_WIDTH_SEMICONDENSED);
    FcConfigSubstitute(nullptr, wanted, FcMatchPattern);
    FcDefaultSubstitute(wanted);
    FcResult result = FcResultNoMatch;
    FcPattern* found = FcFontMatch(nullptr, wanted, &result);
    FT_Face face = nullptr;
    FcChar8* file = nullptr;
    int index = 0;
    if (found && FcPatternGetString(found, FC_FILE, 0, &file) == FcResultMatch) {
        FcPatternGetInteger(found, FC_INDEX, 0, &index);
        if (FT_New_Face(library(), reinterpret_cast<const char*>(file), index, &face) != 0) face = nullptr;
    }
    if (found) FcPatternDestroy(found);
    FcPatternDestroy(wanted);
    return FacePtr(face);
}

// Calls put(x, y, coverage) for every covered pixel of the text, whose pen starts at 0 on the baseline (y downwards).
// Returns the width.
template <class Put>
int each_pixel(FT_Face face, const std::vector<char32_t>& text, Put put) {
    int pen = 0;
    for (const char32_t c : text) {
        if (FT_Load_Char(face, c, FT_LOAD_RENDER) != 0) continue;
        const FT_GlyphSlot glyph = face->glyph;
        const FT_Bitmap& bitmap = glyph->bitmap;
        for (int y = 0; y < static_cast<int>(bitmap.rows); ++y)
            for (int x = 0; x < static_cast<int>(bitmap.width); ++x)
                if (const uint8_t covered = bitmap.buffer[y * bitmap.pitch + x])
                    put(pen + glyph->bitmap_left + x, y - glyph->bitmap_top, covered);
        pen += static_cast<int>(glyph->advance.x >> 6);
    }
    return pen;
}

}  // namespace

struct SystemFont::Face {
    FacePtr face;
    int ascent = 0;
    int line_height = 0;
};

SystemFont::SystemFont(const std::string& family_utf8, int height, const FontOptions& options)
    : face_(std::make_unique<Face>()) {
    if (height <= 0) return;
    FacePtr face = open_face(family_utf8, options);
    if (!face) return;
    int pixels = height;
    if (options.height_mode == FontHeight::Cell) {
        const int cell = face->ascender - face->descender;
        if (cell > 0) pixels = height * face->units_per_EM / cell;
    }
    if (FT_Set_Pixel_Sizes(face.get(), 0, static_cast<FT_UInt>(pixels)) != 0) return;
    const FT_Size_Metrics& metrics = face->size->metrics;
    face_->ascent = static_cast<int>(metrics.ascender >> 6);
    face_->line_height = options.height_mode == FontHeight::Cell
                             ? height
                             : static_cast<int>(std::max(metrics.height, metrics.ascender - metrics.descender) >> 6);
    face_->face = std::move(face);
}

SystemFont::~SystemFont() = default;
SystemFont::SystemFont(SystemFont&&) noexcept = default;
SystemFont& SystemFont::operator=(SystemFont&&) noexcept = default;

bool SystemFont::ok() const {
    return face_->face != nullptr;
}

int SystemFont::width(std::string_view utf8) const {
    if (!ok()) return 0;
    return each_pixel(face_->face.get(), code_points(utf8), [](int, int, uint8_t) {});
}

int SystemFont::ascent() const {
    return face_->ascent;
}

int SystemFont::line_height() const {
    return face_->line_height;
}

void SystemFont::draw(std::string_view utf8, const PutPixel& put) const {
    if (!ok()) return;
    const std::vector<char32_t> text = code_points(utf8);
    const int right = each_pixel(face_->face.get(), text, [](int, int, uint8_t) {});
    const int top = -face_->ascent;
    const int bottom = face_->line_height - face_->ascent;
    each_pixel(face_->face.get(), text, [&](int x, int y, uint8_t covered) {
        if (x >= 0 && x < right && y >= top && y < bottom) put(x, y, covered);
    });
}

}  // namespace re
