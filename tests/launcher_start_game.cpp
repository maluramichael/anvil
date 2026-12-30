// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Stands in for a game in test_launcher_start.cpp: <exit code> <milliseconds to live> [file it writes at its end]
#include <cstdlib>
#include <fstream>

#include "re/clock.h"

int main(int argc, char** argv) {
    if (argc < 3) return 99;
    re::sleep_ms(static_cast<uint32_t>(std::atoi(argv[2])));
    if (argc > 3) std::ofstream(argv[3]) << "alive";
    return std::atoi(argv[1]);
}
