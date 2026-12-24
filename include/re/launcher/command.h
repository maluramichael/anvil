// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Command lines by the rules of CommandLineToArgvW and the Windows C runtime.
#pragma once
#include <string>
#include <vector>

namespace re {
namespace launcher {

std::string quote_argument(const std::string& arg);
std::string join_command_line(const std::vector<std::string>& args);
std::vector<std::string> split_command_line(const std::string& line);  // arguments only, no program name

}  // namespace launcher
}  // namespace re
