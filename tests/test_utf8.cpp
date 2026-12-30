// SPDX-License-Identifier: Apache-2.0
// re/utf8.h, and next_utf8 of the launcher canvas that is built on it: whole, cut and overlong sequences.
#include <string>
#include <vector>

#include "re/launcher/canvas.h"
#include "re/test.h"
#include "re/utf8.h"

namespace {

using re::test::check;

// What next_utf8 returns for the whole text, one entry per call.
std::vector<uint32_t> walk(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t at = 0; at < s.size();) out.push_back(re::launcher::ui::next_utf8(s, &at));
    return out;
}

}  // namespace

RE_TEST(utf8_next_of_the_launcher) {
    using U = std::vector<uint32_t>;
    check(walk("a\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80") == U{'a', 0xE4, 0x20AC, 0x1F600}, "one to four bytes");
    check(walk("a\xE2\x82") == U{'a', 0xFFFD}, "cut at the end");
    check(walk("\xC3z") == U{0xFFFD, 'z'}, "cut before the next letter");
    check(walk("\x80\xFF") == U{0xFFFD, 0xFFFD}, "bytes that start no sequence");
    check(walk("\xC0\xAF") == U{'/'}, "an overlong form is taken as it is");
    size_t at = 1;
    check(re::launcher::ui::next_utf8("a", &at) == 0 && at == 2, "at the end: 0, one step on");
    std::string back;
    for (const uint32_t code : {0x61u, 0xE4u, 0x20ACu, 0x1F600u}) re::launcher::ui::append_utf8(&back, code);
    check(back == "a\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80", "append_utf8 writes them back");
}

RE_TEST(utf8_code_points) {
    using V = std::vector<char32_t>;
    check(re::code_points("a\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80") == V{U'a', 0xE4, 0x20AC, 0x1F600},
          "one to four bytes");
    check(re::code_points("a\xF0\x9F") == V{U'a', 0xFFFD}, "cut at the end");
    check(re::code_points(std::string_view("\xE2\x82\xAC", 2)) == V{0xFFFD}, "the view ends the text");
    check(re::code_points("\xC0\xAF") == V{U'/'}, "an overlong form is taken as it is");
    check(re::code_points("").empty(), "an empty text");
    size_t pos = 1;
    char32_t c = U'x';
    check(!re::next_code_point("a", &pos, &c) && pos == 1 && c == U'x', "at the end: false, nothing changed");
    std::string out = ">";
    re::append_utf8(out, 0x20AC);
    check(out == ">\xE2\x82\xAC", "append_utf8 appends");
}
