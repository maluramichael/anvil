// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/key_names.h"

#include <cstdio>

#include "re/vk.h"

namespace re {
namespace {

constexpr int kLastCode = 0xFF;

struct Named {
    int code;
    const char* name;
};

// Every code with a name, apart from the ranges below.
constexpr Named kNamed[] = {
    {kVkLButton, "MouseLeft"},
    {kVkRButton, "MouseRight"},
    {kVkMButton, "MouseMiddle"},
    {kVkBack, "Backspace"},
    {kVkTab, "Tab"},
    {kVkReturn, "Enter"},
    {kVkShift, "Shift"},
    {kVkControl, "Ctrl"},
    {kVkMenu, "Alt"},
    {kVkPause, "Pause"},
    {kVkCapital, "CapsLock"},
    {kVkEscape, "Escape"},
    {kVkSpace, "Space"},
    {kVkPrior, "PageUp"},
    {kVkNext, "PageDown"},
    {kVkEnd, "End"},
    {kVkHome, "Home"},
    {kVkLeft, "Left"},
    {kVkUp, "Up"},
    {kVkRight, "Right"},
    {kVkDown, "Down"},
    {kVkInsert, "Insert"},
    {kVkDelete, "Delete"},
    {kVkMultiply, "Num*"},
    {kVkAdd, "Num+"},
    {kVkSeparator, "NumSeparator"},
    {kVkSubtract, "Num-"},
    {kVkDecimal, "Num."},
    {kVkDivide, "Num/"},
    {kVkOem1, ";"},
    {kVkOemPlus, "="},
    {kVkOemComma, ","},
    {kVkOemMinus, "-"},
    {kVkOemPeriod, "."},
    {kVkOem2, "/"},
    {kVkOem3, "`"},
    {kVkOem4, "["},
    {kVkOem5, "\\"},
    {kVkOem6, "]"},
    {kVkOem7, "'"},
};

// Spellings that are read but never written.
constexpr Named kAliases[] = {
    {kVkOemComma, "Comma"}, {kVkOemPlus, "+"},         {kVkEscape, "Esc"},         {kVkReturn, "Return"},
    {kVkOem7, "Quote"},     {kVkLButton, "LeftMouse"}, {kVkRButton, "RightMouse"}, {kVkMButton, "MiddleMouse"},
};

constexpr const char* kDigits[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
constexpr const char* kLetters[] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
                                    "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
constexpr const char* kNumpad[] = {"Num0", "Num1", "Num2", "Num3", "Num4", "Num5", "Num6", "Num7", "Num8", "Num9"};
constexpr const char* kFunction[] = {"F1",  "F2",  "F3",  "F4",  "F5",  "F6",  "F7",  "F8",
                                     "F9",  "F10", "F11", "F12", "F13", "F14", "F15", "F16",
                                     "F17", "F18", "F19", "F20", "F21", "F22", "F23", "F24"};

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool same_name(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}

// "0x41" or "65"; 0 if it is no code. One digit never gets here, it is the name of the digit key.
int code_from_number(std::string_view text) {
    const bool hex = text.size() > 2 && text[0] == '0' && lower(text[1]) == 'x';
    const int base = hex ? 16 : 10;
    int code = 0;
    for (size_t i = hex ? 2 : 0; i < text.size(); ++i) {
        const char c = lower(text[i]);
        int digit = base;
        if (c >= '0' && c <= '9') digit = c - '0';
        if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        if (digit >= base) return 0;
        code = code * base + digit;
        if (code > kLastCode) return 0;
    }
    return code;
}

std::string_view trimmed(std::string_view text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

}  // namespace

bool is_no_key(std::string_view text) {
    return same_name(trimmed(text), kNoKey);
}

const char* key_name(int vk) {
    if (vk >= '0' && vk <= '9') return kDigits[vk - '0'];
    if (vk >= 'A' && vk <= 'Z') return kLetters[vk - 'A'];
    if (vk >= kVkNumpad0 && vk <= kVkNumpad9) return kNumpad[vk - kVkNumpad0];
    if (vk >= kVkF1 && vk <= kVkF24) return kFunction[vk - kVkF1];
    for (const Named& key : kNamed)
        if (key.code == vk) return key.name;
    return "";
}

int key_from_name(std::string_view name) {
    if (name.empty()) return 0;
    for (int vk = 1; vk <= kLastCode; ++vk)
        if (same_name(name, key_name(vk))) return vk;
    for (const Named& alias : kAliases)
        if (same_name(name, alias.name)) return alias.code;
    return code_from_number(name);
}

std::string key_list_text(const std::vector<int>& keys) {
    std::string text;
    for (const int vk : keys) {
        if (vk <= 0 || vk > kLastCode) continue;
        if (!text.empty()) text += ',';
        if (vk == kVkOemComma) {
            text += "Comma";
        } else if (*key_name(vk)) {
            text += key_name(vk);
        } else {
            char number[8];
            std::snprintf(number, sizeof(number), "0x%02X", static_cast<unsigned>(vk));
            text += number;
        }
    }
    return text.empty() ? kNoKey : text;
}

std::vector<int> keys_from_list(std::string_view text) {
    std::vector<int> keys;
    while (!text.empty()) {
        const size_t comma = text.find(',');
        const int vk = key_from_name(trimmed(text.substr(0, comma)));
        if (vk) keys.push_back(vk);
        text = comma == std::string_view::npos ? std::string_view() : text.substr(comma + 1);
    }
    return keys;
}

}  // namespace re
