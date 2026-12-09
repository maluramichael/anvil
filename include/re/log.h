// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#pragma once
#include <string>

namespace re {

// Schreibt in die Logdatei (log_open) und in den Debugger-Ausgabestrom (Windows) bzw. nach stderr (sonst).
void log_open(const std::string& path);
void log_line(const char* fmt, ...);

}  // namespace re
