// SPDX-License-Identifier: Apache-2.0
// re/system_font.h with the fonts of the system it runs on, built only where anvil::text is.
#include <algorithm>
#include <string>

#include "re/system_font.h"
#include "re/test.h"

// fontconfig leaks a few hundred bytes while it reads its own configuration (seen with 2.15, Ubuntu 24.04).
// NOLINTNEXTLINE(bugprone-reserved-identifier): the name LeakSanitizer asks for.
extern "C" const char* __lsan_default_suppressions() {
    return "leak:libfontconfig\n";
}

namespace {

using re::FontHeight;
using re::SystemFont;
using re::test::check;

struct Drawn {
    int pixels = 0;
    bool inside = true;
};

Drawn draw(const SystemFont& font, const std::string& text) {
    Drawn out;
    const int width = font.width(text);
    font.draw(text, [&](int x, int y, uint8_t coverage) {
        ++out.pixels;
        out.inside = out.inside && coverage > 0 && x >= 0 && x < width && y >= -font.ascent() &&
                     y < font.line_height() - font.ascent();
    });
    return out;
}

}  // namespace

RE_TEST(text_unknown_family) {
    const SystemFont font("no such family 4711", 20);
    check(font.ok(), "a substitute is taken");
    check(font.ascent() > 0 && font.line_height() >= font.ascent(), "it has a line");
    check(font.width("ii") < font.width("WW"), "ii is narrower than WW");
}

RE_TEST(text_draw_inside_the_line) {
    for (const FontHeight mode : {FontHeight::Pixels, FontHeight::Cell}) {
        re::FontOptions options;
        options.height_mode = mode;
        const SystemFont font("sans-serif", 24, options);
        const Drawn drawn = draw(font, "j\xC3\x85gy_ W");
        check(drawn.pixels > 0 && drawn.inside, "pixels only inside the line");
        check(mode != FontHeight::Cell || font.line_height() == 24, "the cell is the height given");
    }
}

RE_TEST(text_options) {
    re::FontOptions bold;
    bold.bold = true;
    re::FontOptions narrow;
    narrow.semi_condensed = true;
    const std::string text = "The quick brown fox";
    const int normal = SystemFont("sans-serif", 20).width(text);
    check(SystemFont("sans-serif", 20, bold).width(text) >= normal, "bold is not narrower");
    check(SystemFont("sans-serif", 20, narrow).width(text) <= normal, "semi condensed is not wider");
}

RE_TEST(text_umlaut) {
    const SystemFont font("sans-serif", 20);
    check(font.width("\xC3\xA4") > font.width("") && draw(font, "\xC3\xA4").pixels > 0, "an umlaut is drawn");
}

RE_TEST(text_no_height) {
    const SystemFont font("sans-serif", 0);
    check(!font.ok() && font.width("a") == 0 && draw(font, "a").pixels == 0, "nothing without a height");
}
