// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// re/ini.h: the typed values, the rules of the games and the encodings.
#include <clocale>

#include "re/ini.h"
#include "re/test.h"

namespace {

using re::IniFile;
using re::IniRules;
using re::test::check;

std::string got(const IniFile& ini, const char* section, const char* key) {
    return ini.get(section, key).value_or("?");
}

IniFile parsed(const std::string& text, const IniRules& rules = {}) {
    IniFile ini(rules);
    ini.parse(text);
    return ini;
}

std::string utf16(const char16_t* text) {
    std::string out;
    for (; *text; ++text) out += {static_cast<char>(*text & 0xFF), static_cast<char>(*text >> 8)};
    return out;
}

}  // namespace

RE_TEST(ini_typed_values) {
    const IniFile ini = parsed(
        "n = -42\nbad = 12abc\nempty =\nbig = 99999999999\nf = 2.5\ncomma = 2,5\n"
        "a = TRUE\nb = off\nc = Yes\nd = 0\ne = maybe\n");
    check(ini.get_int("", "n", 7) == -42, "a number");
    check(ini.get_int("", "bad", 7) == 7 && ini.get_int("", "empty", 7) == 7 && ini.get_int("", "big", 7) == 7 &&
              ini.get_int("", "none", 7) == 7,
          "not a number or missing: the fallback");
    check(ini.get_bool("", "a", false) && ini.get_bool("", "c", false), "words for true");
    check(!ini.get_bool("", "b", true) && !ini.get_bool("", "d", true), "words for false");
    check(ini.get_bool("", "e", true) && !ini.get_bool("", "e", false) && ini.get_bool("", "none", true),
          "any other word: the fallback");
    const std::string locale = std::setlocale(LC_NUMERIC, nullptr);
    if (!std::setlocale(LC_NUMERIC, "de_DE.UTF-8")) std::setlocale(LC_NUMERIC, "German");
    check(ini.get_float("", "f", 0) == 2.5, "the point, also under a locale with a comma");
    check(ini.get_float("", "comma", 1.5) == 1.5 && ini.get_float("", "bad", 1.5) == 1.5, "not a float");
    std::setlocale(LC_NUMERIC, locale.c_str());

    IniFile out;
    out.set_int("s", "n", -3);
    out.set_bool("s", "yes", true);
    out.set_bool("s", "no", false);
    check(out.get_int("s", "n", 0) == -3 && got(out, "s", "yes") == "1" && got(out, "s", "no") == "0",
          "set_int and set_bool");
}

RE_TEST(ini_comment_rule) {
    const IniFile ini = parsed("; a = 1\n  # b = 2\nc = 3 ; not a comment\nd = #x\n");
    check(!ini.get("", "; a") && !ini.get("", "a") && !ini.get("", "b"), "';' and '#' at the start are comments");
    check(got(ini, "", "c") == "3 ; not a comment" && got(ini, "", "d") == "#x", "behind a value they belong to it");
}

RE_TEST(ini_remove) {
    IniFile ini = parsed("a = 1\n[s]\n; keep\na = 2\nb = 3\n");
    check(ini.remove("S", "A"), "removed");
    check(!ini.remove("s", "a") && !ini.remove("none", "b"), "nothing to remove");
    IniFile want = parsed("a = 1\n[s]\n; keep\nb = 3\n");
    check(ini.text() == want.text(), "only that line is gone");
}

RE_TEST(ini_rule_last_wins) {
    const std::string text = "[s]\na = 1\na = 2\n";
    check(got(parsed(text), "s", "a") == "1", "default: the first");
    IniRules rules;
    rules.last_wins = true;
    IniFile ini = parsed(text, rules);
    check(got(ini, "s", "a") == "2", "the last");
    ini.set("s", "a", "3");
    check(ini.text() == parsed("[s]\na = 1\na = 3\n").text(), "set changes the last, the first stays");
}

RE_TEST(ini_rule_exact_keys) {
    const std::string text = "[S]\nKey = 1\n";
    check(got(parsed(text), "s", "key") == "1", "default: without case");
    IniRules rules;
    rules.exact_keys = true;
    IniFile ini = parsed(text, rules);
    check(!ini.get("s", "Key") && !ini.get("S", "key") && got(ini, "S", "Key") == "1", "with case");
    ini.set("S", "key", "2");
    check(got(ini, "S", "Key") == "1" && got(ini, "S", "key") == "2", "another case is another key");
}

RE_TEST(ini_rule_keep_quotes) {
    const std::string text = "a = \"x\"\n";
    check(got(parsed(text), "", "a") == "x", "default: without quotes");
    IniRules rules;
    rules.keep_quotes = true;
    IniFile ini(rules);
    ini.parse(text);
    check(got(ini, "", "a") == "\"x\"", "with quotes");
    ini.set("", "a", got(ini, "", "a"));
    check(ini.text() == parsed(text).text(), "written as given, not quoted twice");
}

RE_TEST(ini_rule_separator_and_line_end) {
    IniFile plain;
    plain.set("", "a", "1");
#ifdef _WIN32
    check(plain.text() == "a = 1\r\n", "default for a new file");
#else
    check(plain.text() == "a = 1\n", "default for a new file");
#endif
    IniRules rules;
    rules.separator = "=";
    rules.line_end = "\r\n";
    IniFile ini(rules);
    ini.set("", "a", "1");
    check(ini.text() == "a=1\r\n", "the separator and line end of the rules");
    ini.parse("b = 2\n");
    ini.set("", "b", "3");
    ini.set("", "c", "4");
    check(ini.text() == "b = 3\nc=4\n", "an existing file keeps its line end and its lines their spacing");
}

RE_TEST(ini_rule_rewrite_line) {
    IniRules rules;
    rules.rewrite_line = true;
    IniFile ini(rules);
    ini.parse("[a]\r\n  X=1\r\n\r\n[b]\r\n");
    ini.set("a", "x", "2");
    ini.set("a", "y", "3");
    ini.set("c", "z", "4");
    check(ini.text() == "[a]\r\nx = 2\r\ny = 3\r\n\r\n[b]\r\n[c]\r\nz = 4\r\n", "lines written anew, no empty line");
    ini.parse("[DisPlay]\r\nWidth = 800\r\nwidth = 900\r\n");
    ini.set("DISPLAY", "width", "1024");
    check(ini.text() == "[DisPlay]\r\nwidth = 1024\r\nwidth = 900\r\n", "the key as called, the first line only");
}

// Without sections, CRLF: one set changes one line and nothing else.
RE_TEST(ini_without_sections_keeps_bytes) {
    IniFile ini = parsed("// other\r\nwidth=800\r\nheight = 600\r\n");
    ini.set("", "width", "1024");
    check(ini.text() == "// other\r\nwidth=1024\r\nheight = 600\r\n", "CRLF and the rest stay");
}

RE_TEST(ini_utf16_byte_for_byte) {
    const std::string before = utf16(u"\uFEFF; \u00E4\r\n[a]\r\nx=1\r\ny=M\u00FCller\r\n");
    IniFile ini = parsed(before);
    ini.set("a", "x", "2");
    check(ini.text() == utf16(u"\uFEFF; \u00E4\r\n[a]\r\nx=2\r\ny=M\u00FCller\r\n"), "only one value differs");

    IniRules rules;
    rules.line_end = "\r\n";
    IniFile fresh(true, rules);  // the code page does not apply to UTF-16
    fresh.set_utf16(true);
    fresh.parse("");  // what load() does for a missing file
    check(fresh.set("", "x", "\xC3\xBC"), "set");
    check(fresh.text() == utf16(u"\uFEFFx = \u00FC\r\n"), "a new file as UTF-16 when asked");
    fresh.parse("x = 1\n");
    check(fresh.text() == "x = 1\n", "a file that is read keeps its own encoding");
}

RE_TEST(ini_ansi_keeps_bytes) {
    IniFile ini(true);
    ini.parse("; \xFC\r\nname=M\xFCller\r\nx=1\r\n");
    ini.set("", "x", "2");
    check(ini.text() == "; \xFC\r\nname=M\xFCller\r\nx=2\r\n", "every other byte stays");
}

RE_TEST(ini_respell) {
    IniFile ini = parsed("[S]\n ; vsync = 0\n  VSync  =  \"1\"\n");
    check(ini.spelling("s", "vsync") == "VSync" && ini.spelling("s", "none").empty(), "as the file spells it");
    check(ini.respell("s", "vsync") && !ini.respell("s", "none"), "only a key that is there");
    check(ini.text() == parsed("[S]\n ; vsync = 0\n  vsync  =  \"1\"\n").text(), "the rest of the line stays");
}
