// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Stands in for the game of the sample launcher: it writes down what it was started with and ends.
#include <fstream>

int main(int argc, char** argv) {
    std::ofstream log("lantern-engine.log");
    for (int i = 1; i < argc; ++i) log << argv[i] << '\n';
    return 0;
}
