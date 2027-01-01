// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Names of the virtual-key codes (re/key_names.h).
#include <set>
#include <string>
#include <vector>

#include "re/key_names.h"
#include "re/test.h"
#include "re/vk.h"

namespace {

using re::test::check;

RE_TEST(key_names_survive_name_and_back) {
    std::set<std::string> names;
    int named = 0;
    for (int vk = 0; vk <= 0xFF; ++vk) {
        const std::string name = re::key_name(vk);
        if (name.empty()) continue;
        ++named;
        check(names.insert(name).second, "two codes are called " + name);
        check(re::key_from_name(name) == vk, "name and back: " + name);
    }
    check(named > 100, "the table has " + std::to_string(named) + " names");
    check(std::string(re::key_name(re::kVkF24)) == "F24", "F24");
    check(std::string(re::key_name(re::kVkNumpad9)) == "Num9", "Num9");
    check(std::string(re::key_name(re::kVkOemComma)) == ",", "the comma key stays ,");
    check(std::string(re::key_name(-1)).empty() && std::string(re::key_name(1000)).empty(), "out of range");
}

RE_TEST(key_names_read_other_spellings) {
    check(re::key_from_name("pageup") == re::kVkPrior, "without regard to case");
    check(re::key_from_name("Comma") == re::kVkOemComma, "Comma");
    check(re::key_from_name(",") == re::kVkOemComma, ",");
    check(re::key_from_name("0x41") == 'A', "hex");
    check(re::key_from_name("65") == 'A', "plain number");
    check(re::key_from_name("1") == '1', "one digit is the digit key");
    for (const char* unknown : {"", "Blah", "0x", "0x100", "256", "0x4g", "None"})
        check(re::key_from_name(unknown) == 0, std::string("unknown: ") + unknown);
}

// Values that tests/test_launcher_ui.cpp has the launcher write.
RE_TEST(key_names_the_launcher_wrote_are_read) {
    check(re::key_from_name("MouseRight") == re::kVkRButton, "MouseRight");
    check(re::key_from_name("Delete") == re::kVkDelete, "Delete");
    check(re::key_from_name("Shift") == re::kVkShift, "Shift");
}

RE_TEST(key_names_lists) {
    const std::vector<int> two = {'K', re::kVkSpace};
    check(re::key_list_text(two) == "K,Space", "list, is " + re::key_list_text(two));
    check(re::keys_from_list(" K , Space ,Blah,, ") == two, "spaces and an unknown part");
    check(re::keys_from_list("").empty(), "legacy empty list");
    check(re::key_list_text({}) == re::kNoKey && re::keys_from_list(re::kNoKey).empty() && re::is_no_key(" None "),
          "explicitly unbound round trip");
    const std::vector<int> comma = {re::kVkOemComma, 0x07, re::kVkOemPeriod};
    check(re::key_list_text(comma) == "Comma,0x07,.", "comma key in a list, is " + re::key_list_text(comma));
    check(re::keys_from_list(re::key_list_text(comma)) == comma, "the list survives text and back");
}

}  // namespace
