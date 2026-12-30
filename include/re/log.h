// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#pragma once
#include <string>

namespace re {

// Writes to the log file (log_open) and to the debugger output stream (Windows) or to stderr (elsewhere).
void log_open(const std::string& path);
void log_line(const char* fmt, ...);

}  // namespace re
