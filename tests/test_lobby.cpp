// SPDX-License-Identifier: Apache-2.0
// Lobby-Kern (re/lobby.h, re/lobby_server.h, HANDBUCH.md Abschnitt 40) mit einem Spielzeug-Protokoll: Anmelden,
// Auffrischen, fremde Adresse, Höchstzahlen, Rate-Limit, Liste in Seiten, Vermitteln, Ablauf, falsche Version,
// Optionen und Umgebung, Adressen im Protokoll, und einmal echt über UDP auf 127.0.0.1 mit -health.
// Dass die Pakete der Spiele gleich bleiben, prüfen deren eigene Tests (re-sacredgold tests/test_net.cpp, re-nfsu
// tests/test_lobby.cpp) gegen ihren Adapter.
#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "re/lobby.h"
#include "re/lobby_server.h"
#include "re/test.h"

using re::test::check;
namespace lb = re::lobby;

namespace {

// Kopf: "TOYL", Version, Typ, Nonce (u32 little-endian). Zahlen little-endian.
struct Toy {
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
                                        const std::vector<lb::Listed<Toy>>& entries) {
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
    static std::vector<uint8_t> health_request(uint32_t nonce) { return Out(List, nonce).u(0, 2).b; }
    static bool health_reply(const uint8_t* p, size_t n, uint32_t nonce) {
        return n >= 10 && accepts(p, n) && p[5] == Listing && read(p + 6, 4) == nonce;
    }
};

using Registry = lb::Registry<Toy>;
const Toy::Address kHost{0x0a000001u, 4000}, kOther{0x0a000002u, 4000}, kPlayer{0x0a000003u, 5000};

std::vector<Toy::Datagram> send(Registry& r, const Toy::Address& from, const std::vector<uint8_t>& p, double now = 0) {
    std::vector<Toy::Datagram> out;
    r.handle(from, p.data(), p.size(), now, &out);
    return out;
}
std::vector<uint8_t> reg(uint64_t key, uint8_t players, uint32_t nonce = 7) {
    return Toy::Out(Toy::Register, nonce).u(key, 8).u(players, 1).b;
}
uint8_t type(const Toy::Datagram& d) {
    return d.data.size() > 5 ? d.data[5] : 0;
}
uint64_t field(const Toy::Datagram& d, size_t at, int bytes) {
    return d.data.size() >= at + size_t(bytes) ? Toy::read(d.data.data() + at, bytes) : ~0ull;
}

}  // namespace

RE_TEST(lobby_register_refresh_and_unregister) {
    Registry r;
    auto out = send(r, kHost, reg(42, 2));
    check(out.size() == 1 && type(out[0]) == Toy::Registered && field(out[0], 6, 4) == 7 && field(out[0], 10, 4) == 1 &&
              field(out[0], 14, 2) == 10 && field(out[0], 16, 4) == kHost.ip,
          "Anmelden: Nonce, Nummer 1, Takt 10 s, gesehene Adresse");
    out = send(r, kHost, reg(42, 3), 5);
    check(r.sessions().size() == 1 && r.sessions()[0].info.players == 3 && r.stats().refreshed == 1,
          "gleicher Schlüssel von derselben Adresse frischt auf");
    out = send(r, kOther, reg(42, 9), 6);
    check(out.size() == 1 && type(out[0]) == Toy::Refused && field(out[0], 10, 1) == uint8_t(lb::Refuse::BadRequest) &&
              r.sessions()[0].info.players == 3,
          "fremder Schlüssel einer Sitzung von anderer Adresse wird abgelehnt");
    send(r, kOther, Toy::Out(Toy::Unregister, 1).u(42, 8).b, 7);
    send(r, kHost, Toy::Out(Toy::Unregister, 1).u(43, 8).b, 8);
    check(r.sessions().size() == 1, "Abmelden nur mit Schlüssel und Adresse");
    send(r, kHost, Toy::Out(Toy::Unregister, 1).u(42, 8).b, 9);
    check(r.sessions().empty() && r.stats().unregistered == 1, "Abmelden entfernt die Sitzung");
}

RE_TEST(lobby_limits_per_address_and_total) {
    lb::Config cfg;
    cfg.max_per_address = 2;
    cfg.max_sessions = 3;
    Registry r(cfg);
    send(r, kHost, reg(1, 1));
    send(r, kHost, reg(2, 1));
    auto out = send(r, kHost, reg(3, 1));
    check(r.sessions().size() == 2 && type(out[0]) == Toy::Refused &&
              field(out[0], 10, 1) == uint8_t(lb::Refuse::PerAddress),
          "höchstens 2 je Adresse");
    send(r, kOther, reg(4, 1));
    out = send(r, kPlayer, reg(5, 1));
    check(r.sessions().size() == 3 && field(out[0], 10, 1) == uint8_t(lb::Refuse::Full) && r.stats().refused == 2,
          "höchstens 3 insgesamt");
}

RE_TEST(lobby_rejects_foreign_and_broken_packets_before_the_rate_limit) {
    lb::Config cfg;
    cfg.rate_burst = 2;
    cfg.rate_per_second = 1;
    Registry r(cfg);
    for (int i = 0; i < 5; ++i) send(r, kHost, {'X', 'Y', 'Z', 'W', 1, 1, 0, 0, 0, 0});
    check(r.stats().malformed == 5 && r.stats().rate_limited == 0 && r.tracked_addresses() == 0,
          "fremde Kennung kostet keine Marke");
    check(send(r, kHost, std::vector<uint8_t>(65, 'T')).empty(), "zu groß: verworfen");
    check(send(r, kHost, {'T', 'O', 'Y', 'L', 1, Toy::List}).empty() && r.stats().malformed == 7, "zu kurz: verworfen");
    auto out = send(r, kHost, Toy::Out(Toy::List, 1).u(0, 2).b);
    out = send(r, kHost, Toy::Out(Toy::List, 1).u(0, 2).b);
    check(out.empty() && r.stats().rate_limited == 1, "nach 2 Anfragen (eine kaputte zählte) greift das Rate-Limit");
    check(send(r, kHost, Toy::Out(Toy::List, 1).u(0, 2).b, 1.5).size() == 1, "nach 1,5 s wieder eine Marke");
    std::vector<uint8_t> old = Toy::Out(Toy::List, 9).u(0, 2).b;
    old[4] = 2;
    out = send(r, kOther, old);
    check(out.size() == 1 && type(out[0]) == Toy::Refused && field(out[0], 6, 4) == 0 &&
              field(out[0], 10, 1) == uint8_t(lb::Refuse::Version),
          "andere Version: Ablehnung mit Nonce 0");
}

RE_TEST(lobby_lists_in_pages_and_introduces) {
    Registry r;
    send(r, kHost, reg(1, 1), 0);
    send(r, kOther, reg(2, 2), 3);
    send(r, kPlayer, reg(3, 3), 6);
    auto out = send(r, kPlayer, Toy::Out(Toy::List, 5).u(1, 2).b, 10);
    check(out.size() == 1 && type(out[0]) == Toy::Listing && field(out[0], 10, 2) == 1 && field(out[0], 12, 2) == 2 &&
              field(out[0], 14, 2) == 3 && field(out[0], 16, 1) == 1 && field(out[0], 17, 4) == 3 &&
              field(out[0], 22, 2) == 4,
          "Seite 2 von 2: drei Sitzungen, ein Eintrag, Alter 4 s");
    out = send(r, kPlayer, Toy::Out(Toy::Join, 8).u(2, 4).b, 11);
    check(out.size() == 2 && type(out[0]) == Toy::JoinInfo && field(out[0], 14, 4) == kOther.ip &&
              out[1].addr.ip == kOther.ip && type(out[1]) == Toy::Introduce && field(out[1], 14, 4) == kPlayer.ip,
          "Beitreten: Adresse des Hosts an den Spieler, Adresse des Spielers an den Host");
    out = send(r, kPlayer, Toy::Out(Toy::Join, 8).u(99, 4).b, 12);
    check(out.size() == 1 && field(out[0], 14, 4) == 0, "unbekannte Sitzung: Adresse 0, kein Vermitteln");
}

RE_TEST(lobby_expires_after_silence) {
    Registry r;
    send(r, kHost, reg(1, 1), 0);
    send(r, kOther, reg(2, 1), 0);
    send(r, kHost, reg(1, 1), 20);
    r.expire(31);
    check(r.sessions().size() == 1 && r.sessions()[0].info.key == 1 && r.stats().expired == 1,
          "30 s ohne Lebenszeichen: fällt aus der Liste");
}

RE_TEST(lobby_server_options_and_environment) {
    const lb::ServerSpec spec{"toy-lobby", "Test", "TOY_LOBBY", 26999, 300};
    lb::Options o = lb::parse_options(spec, {});
    check(o.error.empty() && o.port == 26999 && o.status == 300 && o.bind_ip == 0 && !o.log_addresses,
          "Vorgaben aus der Beschreibung des Spiels");
    o = lb::parse_options(spec, {"-bind", "127.0.0.1", "-port", "1234", "-expiry", "60", "-max-per-address", "2",
                                 "-log-addresses", "-quit", "3"});
    check(o.error.empty() && o.bind_ip == 0x7f000001u && o.port == 1234 && o.cfg.expiry == 60 &&
              o.cfg.max_per_address == 2 && o.log_addresses && o.quit == 3,
          "Optionen gelesen");
    o = lb::parse_options(spec, {"-expiry", "6"});
    check(o.cfg.refresh_seconds == 2, "kurzer Ablauf: Takt mindestens dreimal je Ablauf");
    check(!lb::parse_options(spec, {"-port", "0"}).error.empty() &&
              !lb::parse_options(spec, {"-port", "x"}).error.empty() &&
              !lb::parse_options(spec, {"-bind", "1.2.3"}).error.empty() &&
              !lb::parse_options(spec, {"-nix"}).error.empty(),
          "ungültige Werte sind Fehler (Exitcode 2)");
#ifdef _WIN32
    _putenv_s("TOY_LOBBY_PORT", "4321");
    _putenv_s("TOY_LOBBY_LOG_ADDRESSES", "0");
#else
    setenv("TOY_LOBBY_PORT", "4321", 1);
    setenv("TOY_LOBBY_LOG_ADDRESSES", "0", 1);
#endif
    char prog[] = "toy-lobby";
    char opt[] = "-health";
    char* argv[] = {prog, opt};
    const std::vector<std::string> args = lb::collect_arguments(spec, 2, argv);
    check(args == std::vector<std::string>{"-port", "4321", "-health"},
          "Umgebung vor der Kommandozeile, \"0\" ist aus");
#ifdef _WIN32
    _putenv_s("TOY_LOBBY_PORT", "");
    _putenv_s("TOY_LOBBY_LOG_ADDRESSES", "");
#else
    unsetenv("TOY_LOBBY_PORT");
    unsetenv("TOY_LOBBY_LOG_ADDRESSES");
#endif
    check(lb::show_address(0xcb007117u, 26181, false) == "203.0.113.x:26181" &&
              lb::show_address(0xcb007117u, 26181, true) == "203.0.113.23:26181",
          "Adressen im Protokoll: letzter Teil unkenntlich");
}

// Einmal echt: Server auf 127.0.0.1 (nie 0.0.0.0 im Test: keine Firewall-Abfrage), -health antwortet mit 0.
RE_TEST(lobby_server_answers_health_over_udp) {
    const lb::ServerSpec spec{"toy-lobby", "Test", "TOY_LOBBY", 0, 0};
    char a0[] = "toy-lobby", a1[] = "-bind", a2[] = "127.0.0.1", a3[] = "-port", a4[] = "47913", a5[] = "-quit",
         a6[] = "2", a7[] = "-status", a8[] = "0";
    char* argv[] = {a0, a1, a2, a3, a4, a5, a6, a7, a8};
    int served = -1;
    std::thread server([&] { served = lb::serve<Toy>(spec, 9, argv); });
    lb::Options probe = lb::parse_options(spec, {"-bind", "127.0.0.1", "-port", "47913"});
    int healthy = 1;
    for (int i = 0; i < 10 && healthy != 0; ++i) healthy = lb::health_check<Toy>(probe);
    server.join();
    check(healthy == 0 && served == 0, "-health bekommt die Liste vom laufenden Server, -quit beendet ihn mit 0");
    probe.port = 47914;
    check(lb::health_check<Toy>(probe) == 1, "ohne Server: -health endet mit 1");
}
