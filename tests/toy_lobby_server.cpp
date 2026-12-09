// SPDX-License-Identifier: Apache-2.0
// Ein Lobby-Server mit dem Spielzeug-Protokoll, nur zum Prüfen des Kerns als Container: statisch gelinkt, im Image
// anvil-lobby-base:1 (ohne Shell und libc), mit -health und -http (tests/lobby_linux.sh).
#include "toy_lobby.h"

int main(int argc, char** argv) {
    static const re::lobby::ServerSpec spec{"toy-lobby", "Spielzeug-Lobby zum Prüfen des Kerns", "TOY_LOBBY", 26999, 300,
                                            "test"};
    return re::lobby::serve<re::lobby_test::Toy>(spec, argc, argv);
}
