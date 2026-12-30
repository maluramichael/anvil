// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "sample.h"

#include "re/clock.h"

int main() {
    window_sample::Sample sample;
    while (sample.frame()) re::sleep_ms(15);
}
