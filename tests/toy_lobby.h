// SPDX-License-Identifier: Apache-2.0
// Spielzeug-Protokoll für die Tests des Lobby-Kerns (test_lobby.cpp) und das Prüfprogramm tests/toy_lobby_server.cpp
// (statischer Linux-Build, Lauf im FROM-scratch-Image). Kein echtes Spiel: Kennung "TOYL", Zahlen little-endian.
#pragma once
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include "re/lobby.h"
#include "re/lobby_server.h"

namespace re {
namespace lobby_test {
namespace lb = re::lobby;

// Kopf: "TOYL", Version, Typ, Nonce (u32 little-endian). Zahlen little-endian.
template <bool Hook>
struct ToyT {
    struct Address {
        uint32_t ip = 0;
        uint16_t port = 0;
        bool valid() const { return ip != 0 && port != 0; }
    };
    struct Datagram {
        Address addr;
        std::vector<uint8_t> data;
    };
    struct Info {
        uint64_t key = 0;
        uint8_t players = 0;
        std::string name;
    };
    static constexpr size_t kMaxDatagram = 64;
    static constexpr size_t kPageSize = 2;
    enum : uint8_t { Register = 1, Unregister, List, Join, Registered = 10, Refused, Listing, JoinInfo, Introduce };

    struct Out {
        std::vector<uint8_t> b;
        Out(uint8_t type, uint32_t nonce) {
            b = {'T', 'O', 'Y', 'L', 1, type};
            u(nonce, 4);
        }
        Out& u(uint64_t v, int bytes) {
            for (int i = 0; i < bytes; ++i) b.push_back(uint8_t(v >> (8 * i)));
            return *this;
        }
    };
    static uint64_t read(const uint8_t* p, int bytes) {
        uint64_t v = 0;
        for (int i = 0; i < bytes; ++i) v |= uint64_t(p[i]) << (8 * i);
        return v;
    }

    static bool accepts(const uint8_t* p, size_t n) {
        return n >= 4 && p[0] == 'T' && p[1] == 'O' && p[2] == 'Y' && p[3] == 'L';
    }
    static lb::Parsed<Info> parse(const uint8_t* p, size_t n) {
        lb::Parsed<Info> r;
        if (n < 10) return r;
        r.nonce = uint32_t(read(p + 6, 4));
        if (p[4] != 1) {
            r.kind = lb::Kind::WrongVersion;
            r.nonce = 0;
            return r;
        }
        const uint8_t* body = p + 10;
        const size_t left = n - 10;
        switch (p[5]) {
            case Register:
                if (left < 9) return r;
                r.info.key = read(body, 8);
                r.info.players = body[8];
                r.info.name.assign(reinterpret_cast<const char*>(body + 9), left - 9);
                r.kind = lb::Kind::Register;
                break;
            case Unregister:
                if (left < 8) return r;
                r.key = read(body, 8);
                r.kind = lb::Kind::Unregister;
                break;
            case List:
                if (left < 2) return r;
                r.page = uint16_t(read(body, 2));
                r.kind = lb::Kind::List;
                break;
            case Join:
                if (left < 4) return r;
                r.id = uint32_t(read(body, 4));
                r.kind = lb::Kind::Join;
                break;
            default:
                break;
        }
        return r;
    }
    static std::vector<uint8_t> registered(uint32_t nonce, uint32_t id, uint16_t refresh, const Address& seen) {
        return Out(Registered, nonce).u(id, 4).u(refresh, 2).u(seen.ip, 4).u(seen.port, 2).b;
    }
    static std::vector<uint8_t> refused(uint32_t nonce, lb::Refuse why) {
        return Out(Refused, nonce).u(uint8_t(why), 1).b;
    }
    static std::vector<uint8_t> listing(uint32_t nonce, uint16_t page, uint16_t pages, uint16_t total,
                                        const std::vector<lb::Listed<ToyT>>& entries) {
        Out o(Listing, nonce);
        o.u(page, 2).u(pages, 2).u(total, 2).u(entries.size(), 1);
        for (const auto& e : entries) o.u(e.session->id, 4).u(e.session->info.players, 1).u(e.age_seconds, 2);
        return o.b;
    }
    static std::vector<uint8_t> join_info(uint32_t nonce, uint32_t id, const Address* host) {
        return Out(JoinInfo, nonce).u(id, 4).u(host ? host->ip : 0, 4).u(host ? host->port : 0, 2).b;
    }
    static std::vector<uint8_t> introduce(uint32_t id, const Address& player) {
        return Out(Introduce, 0).u(id, 4).u(player.ip, 4).u(player.port, 2).b;
    }
    // Das Spiel entscheidet, was /hosts zeigt (nur wenn Hook: ToyT<false> hat die Funktion nicht).
    template <bool H = Hook, class = std::enable_if_t<H>>
    static void describe(const Info& i, std::vector<lb::HostField>* fields) {
        fields->push_back(lb::HostField::Text("name", i.name));
        fields->push_back(lb::HostField::Number("players", i.players));
    }
    static std::vector<uint8_t> health_request(uint32_t nonce) { return Out(List, nonce).u(0, 2).b; }
    static bool health_reply(const uint8_t* p, size_t n, uint32_t nonce) {
        return n >= 10 && accepts(p, n) && p[5] == Listing && read(p + 6, 4) == nonce;
    }
};

using Toy = ToyT<true>;
using ToyBare = ToyT<false>;
static_assert(lb::detail::has_describe<Toy>::value && !lb::detail::has_describe<ToyBare>::value,
              "describe ist optional und wird erkannt");

}  // namespace lobby_test
}  // namespace re
