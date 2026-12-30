// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// re/system_font.h on macOS: Core Text finds the font and draws it.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <vector>

#include "re/system_font.h"
#include "re/utf8.h"

namespace re {
namespace {

struct Release {
    void operator()(CFTypeRef object) const { CFRelease(object); }
};
template <class Ref>
using Owned = std::unique_ptr<std::remove_pointer_t<Ref>, Release>;

// A broken sequence becomes U+FFFD, as on the other systems.
Owned<CFStringRef> string_of(std::string_view utf8) {
    const std::vector<char32_t> text = code_points(utf8);
    return Owned<CFStringRef>(CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(text.data()),
                                                      static_cast<CFIndex>(text.size() * sizeof(char32_t)),
                                                      kCFStringEncodingUTF32LE, false));
}

// The family at this size, the font of the system where there is no such family (Core Text alone would give Helvetica).
Owned<CTFontRef> open_font(const std::string& family_utf8, CGFloat size, bool bold) {
    const Owned<CFStringRef> wanted = string_of(family_utf8);
    if (!wanted) return {};
    Owned<CTFontRef> font(CTFontCreateWithName(wanted.get(), size, nullptr));
    const Owned<CFStringRef> family(font ? CTFontCopyFamilyName(font.get()) : nullptr);
    if (!family || CFStringCompare(family.get(), wanted.get(), kCFCompareCaseInsensitive) != kCFCompareEqualTo)
        font.reset(CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, size, nullptr));
    if (font && bold) {
        // nullptr where the family has no bold face: the regular one stays.
        Owned<CTFontRef> heavy(
            CTFontCreateCopyWithSymbolicTraits(font.get(), size, nullptr, kCTFontTraitBold, kCTFontTraitBold));
        if (heavy) font = std::move(heavy);
    }
    return font;
}

Owned<CTLineRef> line_of(std::string_view utf8, CTFontRef font) {
    const Owned<CFStringRef> text = string_of(utf8);
    if (!text) return {};
    // Without the second key Core Text draws black, not in the fill colour of the context.
    const void* keys[] = {kCTFontAttributeName, kCTForegroundColorFromContextAttributeName};
    const void* values[] = {font, kCFBooleanTrue};
    const Owned<CFDictionaryRef> attributes(
        CFDictionaryCreate(nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    const Owned<CFAttributedStringRef> string(CFAttributedStringCreate(nullptr, text.get(), attributes.get()));
    if (!string) return {};
    return Owned<CTLineRef>(CTLineCreateWithAttributedString(string.get()));
}

int width_of(CTLineRef line) {
    return static_cast<int>(std::ceil(CTLineGetTypographicBounds(line, nullptr, nullptr, nullptr)));
}

}  // namespace

struct SystemFont::Face {
    Owned<CTFontRef> font;
    int ascent = 0;
    int line_height = 0;
};

SystemFont::SystemFont(const std::string& family_utf8, int height, const FontOptions& options)
    : face_(std::make_unique<Face>()) {
    if (height <= 0) return;
    Owned<CTFontRef> font = open_font(family_utf8, height, options.bold);
    if (!font) return;
    CGFloat size = height;
    if (options.height_mode == FontHeight::Cell) {
        const CGFloat cell = CTFontGetAscent(font.get()) + CTFontGetDescent(font.get());
        if (cell > 0) size = height * size / cell;
    }
    // ponytail: few families have a narrow face, the glyphs are squeezed to 7/8 (the step of "semi condensed").
    const CGAffineTransform squeeze = CGAffineTransformMakeScale(options.semi_condensed ? 0.875 : 1.0, 1.0);
    font.reset(CTFontCreateCopyWithAttributes(font.get(), size, &squeeze, nullptr));
    if (!font) return;
    const CGFloat ascent = CTFontGetAscent(font.get());
    const CGFloat descent = CTFontGetDescent(font.get());
    if (options.height_mode == FontHeight::Cell) {
        face_->ascent = std::min(static_cast<int>(std::lround(ascent)), height);
        face_->line_height = height;
    } else {
        face_->ascent = static_cast<int>(std::ceil(ascent));
        face_->line_height =
            face_->ascent + static_cast<int>(std::ceil(descent) + std::ceil(CTFontGetLeading(font.get())));
    }
    face_->font = std::move(font);
}

SystemFont::~SystemFont() = default;
SystemFont::SystemFont(SystemFont&&) noexcept = default;
SystemFont& SystemFont::operator=(SystemFont&&) noexcept = default;

bool SystemFont::ok() const {
    return face_->font != nullptr;
}

int SystemFont::width(std::string_view utf8) const {
    if (!ok()) return 0;
    const Owned<CTLineRef> line = line_of(utf8, face_->font.get());
    return line ? width_of(line.get()) : 0;
}

int SystemFont::ascent() const {
    return face_->ascent;
}

int SystemFont::line_height() const {
    return face_->line_height;
}

void SystemFont::draw(std::string_view utf8, const PutPixel& put) const {
    if (!ok()) return;
    const Owned<CTLineRef> line = line_of(utf8, face_->font.get());
    if (!line) return;
    const int right = width_of(line.get());
    const int height = face_->line_height;
    if (right <= 0 || height <= 0) return;

    // White on black in 8 bit grey: the grey value is the coverage. The bitmap holds exactly the line.
    std::vector<uint8_t> coverage(static_cast<size_t>(right) * static_cast<size_t>(height));
    const Owned<CGColorSpaceRef> grey(CGColorSpaceCreateDeviceGray());
    const Owned<CGContextRef> context(CGBitmapContextCreate(coverage.data(), static_cast<size_t>(right),
                                                            static_cast<size_t>(height), 8, static_cast<size_t>(right),
                                                            grey.get(), static_cast<CGBitmapInfo>(kCGImageAlphaNone)));
    if (!context) return;
    CGContextSetGrayFillColor(context.get(), 1, 1);
    CGContextSetShouldSmoothFonts(context.get(), false);                 // no screen emboldening
    CGContextSetTextPosition(context.get(), 0, height - face_->ascent);  // Core Graphics counts from the bottom
    CTLineDraw(line.get(), context.get());

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < right; ++x)
            if (const uint8_t covered = coverage[static_cast<size_t>(y) * static_cast<size_t>(right) + x])
                put(x, y - face_->ascent, covered);
}

}  // namespace re
