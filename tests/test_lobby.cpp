// SPDX-License-Identifier: Apache-2.0
// Lobby-Kern (re/lobby.h, re/lobby_server.h) mit einem Spielzeug-Protokoll: Anmelden,
// Auffrischen, fremde Adresse, Höchstzahlen, Rate-Limit, Liste in Seiten, Vermitteln, Ablauf, falsche Version,
// Optionen und Umgebung, Adressen im Protokoll, einmal echt über UDP auf 127.0.0.1 mit -health, und der HTTP-Port
// (-http: /health, /metrics, /hosts, JSON-Maskierung, kaputte und hängende Verbindungen, einmal echt über TCP).
// Dass die Pakete der Spiele gleich bleiben, prüfen deren eigene Tests (re-sacredgold tests/test_net.cpp, re-nfsu
// tests/test_lobby.cpp) gegen ihren Adapter.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "re/lobby.h"
#include "re/lobby_server.h"
#include "re/test.h"
#include "toy_lobby.h"

using re::test::check;
namespace lb = re::lobby;

namespace {

using re::lobby_test::Toy;
using re::lobby_test::ToyBare;
using Registry = lb::Registry<Toy>;
const Toy::Address kHost{0x0a000001u, 4000}, kOther{0x0a000002u, 4000}, kPlayer{0x0a000003u, 5000};

std::vector<Toy::Datagram> send(Registry& r, const Toy::Address& from, const std::vector<uint8_t>& p, double now = 0) {
    std::vector<Toy::Datagram> out;
    r.handle(from, p.data(), p.size(), now, &out);
    return out;
}
std::vector<uint8_t> reg(uint64_t key, uint8_t players, uint32_t nonce = 7, const std::string& name = "") {
    auto b = Toy::Out(Toy::Register, nonce).u(key, 8).u(players, 1).b;
    b.insert(b.end(), name.begin(), name.end());
    return b;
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
         a6[] = "30", a7[] = "-status", a8[] = "0";
    char* argv[] = {a0, a1, a2, a3, a4, a5, a6, a7, a8};
    int served = -1;
    std::thread server([&] { served = lb::serve<Toy>(spec, 9, argv); });
    lb::Options probe = lb::parse_options(spec, {"-bind", "127.0.0.1", "-port", "47913"});
    int healthy = 1;
    for (int i = 0; i < 10 && healthy != 0; ++i) healthy = lb::health_check<Toy>(probe);
    lb::detail::stop_flag() = 1;  // -quit 30 ist nur der Rückhalt, falls etwas hängt
    server.join();
    check(healthy == 0 && served == 0, "-health bekommt die Liste vom laufenden Server, -quit beendet ihn mit 0");
    probe.port = 47914;
    check(lb::health_check<Toy>(probe) == 1, "ohne Server: -health endet mit 1");
}

// ---- HTTP-Port -----------------------------------------------------------------------------------------------

namespace {
const lb::ServerSpec kHttpSpec{"toy-lobby", "Test", "TOY_LOBBY", 0, 0, "v1.2"};

lb::HttpResponse get(Registry& r, const std::string& path, const std::string& method = "GET", double now = 100) {
    lb::HttpRuntime rt;
    rt.start = 40;
    rt.last_valid = 90;
    return lb::route<Toy>(kHttpSpec, r, rt, lb::HttpRequest{method, path}, now);
}
bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}
}  // namespace

RE_TEST(lobby_http_json_escaping) {
    check(lb::json_string("a\"b\\c\nd\te") == "\"a\\\"b\\\\c\\u000ad\\u0009e\"",
          "Anführungszeichen, \\ und Steuerzeichen");
    check(lb::json_string("Grüße \xe2\x82\xac") == "\"Grüße \xe2\x82\xac\"", "gültiges UTF-8 bleibt");
    check(lb::json_string("a\xff"
                          "b") == "\"a\\ufffdb\"" &&
              lb::json_string("\xc0\x80") == "\"\\ufffd\\ufffd\"" &&
              lb::json_string("\xed\xa0\x80") == "\"\\ufffd\\ufffd\\ufffd\"" &&
              lb::json_string("\xe2\x82") == "\"\\ufffd\\ufffd\"",
          "kaputtes UTF-8 (Einzelbyte, überlang, Ersatzzeichen, abgeschnitten) wird U+FFFD");
}

RE_TEST(lobby_http_request_head) {
    lb::HttpRequest q;
    check(lb::parse_request_head("GET /hosts?x=1 HTTP/1.1\r\nHost: a\r\n\r\n", &q) == lb::HeadState::Ok &&
              q.method == "GET" && q.path == "/hosts",
          "Methode und Pfad ohne Query");
    check(lb::parse_request_head("GET /health HTTP/1.0\n\n", &q) == lb::HeadState::Ok && q.path == "/health",
          "auch mit nacktem Zeilenende");
    check(lb::parse_request_head("GET /health HTTP/1.1\r\nHost", &q) == lb::HeadState::Incomplete,
          "noch nicht vollständig");
    check(lb::parse_request_head("hallo\r\n\r\n", &q) == lb::HeadState::Bad &&
              lb::parse_request_head("GET health HTTP/1.1\r\n\r\n", &q) == lb::HeadState::Bad &&
              lb::parse_request_head("GET /x FTP/1\r\n\r\n", &q) == lb::HeadState::Bad,
          "keine Anfrage: Bad");
    lb::HttpResponse r;
    r.body = "{}";
    const std::string w = lb::http_wire(r);
    check(w.rfind("HTTP/1.1 200 OK\r\n", 0) == 0 && has(w, "Content-Length: 2\r\n") &&
              has(w, "Connection: close\r\n") && w.compare(w.size() - 6, 6, "\r\n\r\n{}") == 0,
          "Antwort: Statuszeile, Länge, kein Keep-Alive");
}

RE_TEST(lobby_http_options) {
    uint32_t ip = 1;
    uint16_t port = 0;
    check(lb::parse_endpoint("8080", &ip, &port) && ip == 0 && port == 8080 &&
              lb::parse_endpoint("127.0.0.1:9", &ip, &port) && ip == 0x7f000001u && port == 9,
          "-http: Port oder ip:port");
    check(!lb::parse_endpoint("", &ip, &port) && !lb::parse_endpoint("0", &ip, &port) &&
              !lb::parse_endpoint("65536", &ip, &port) && !lb::parse_endpoint("1.2.3:80", &ip, &port) &&
              !lb::parse_endpoint("x", &ip, &port) && !lb::parse_endpoint("1.2.3.4:", &ip, &port),
          "ungültige Endpunkte");
    check(!lb::parse_options(kHttpSpec, {}).http && lb::parse_options(kHttpSpec, {"-http", "8080"}).http &&
              !lb::parse_options(kHttpSpec, {"-http", "99999"}).error.empty() &&
              !lb::parse_options(kHttpSpec, {"-http"}).error.empty(),
          "Standard aus, falscher Wert ist ein Fehler");
#ifdef _WIN32
    _putenv_s("TOY_LOBBY_HTTP", "8081");
#else
    setenv("TOY_LOBBY_HTTP", "8081", 1);
#endif
    char prog[] = "toy-lobby";
    char* argv[] = {prog};
    check(lb::collect_arguments(kHttpSpec, 1, argv) == std::vector<std::string>{"-http", "8081"},
          "Umgebung <PRÄFIX>_HTTP");
#ifdef _WIN32
    _putenv_s("TOY_LOBBY_HTTP", "");
#else
    unsetenv("TOY_LOBBY_HTTP");
#endif
}

RE_TEST(lobby_http_pages) {
    Registry r;
    send(r, kHost, reg(1, 3, 7, "Spiel \"eins\"\n\xff"), 50);
    send(r, kOther, reg(2, 1, 7, "zwei"), 80);
    send(r, kPlayer, {'X', 'Y'}, 90);
    lb::HttpResponse h = get(r, "/health");
    check(h.status == 200 && h.body ==
                                 "{\"status\":\"ok\",\"program\":\"toy-lobby\",\"version\":\"v1.2\",\"sessions\":2,"
                                 "\"uptime_seconds\":60}",
          "/health: ok, Programm, Version, Sitzungen, Laufzeit");
    lb::HttpResponse m = get(r, "/metrics");
    check(m.status == 200 && has(m.content_type, "text/plain") && has(m.body, "\ngm_lobby_sessions 2\n") &&
              has(m.body, "\ngm_lobby_requests_total 3\n") && has(m.body, "\ngm_lobby_lists_total 0\n") &&
              has(m.body, "\ngm_lobby_joins_total 0\n") && has(m.body, "\ngm_lobby_dropped_rate_total 0\n") &&
              has(m.body, "\ngm_lobby_dropped_malformed_total 1\n") && has(m.body, "\ngm_lobby_registered_total 2\n") &&
              has(m.body, "\ngm_lobby_seconds_since_last_packet 10.000\n") &&
              has(m.body, "\ngm_lobby_uptime_seconds 60.000\n") &&
              has(m.body, "gm_lobby_info{program=\"toy-lobby\",version=\"v1.2\"} 1"),
          "/metrics: die sechs festen Namen (wie in der Statuszeile) plus Zeit und Version");
    check(!has(m.body, "game=") && !has(m.body, "10.0.0."), "/metrics: kein Label game, keine Adresse");
    lb::HttpResponse hosts = get(r, "/hosts");
    check(
        hosts.status == 200 && hosts.body ==
                                   "{\"program\":\"toy-lobby\",\"total\":2,\"shown\":2,\"truncated\":false,\"hosts\":["
                                   "{\"age_seconds\":50,\"name\":\"Spiel \\\"eins\\\"\\u000a\\ufffd\",\"players\":3},"
                                   "{\"age_seconds\":20,\"name\":\"zwei\",\"players\":1}]}",
        "/hosts: Felder des Protokolls, Alter vom Kern, Name maskiert");
    check(!has(hosts.body, "10.0.0") && !has(hosts.body, "4000"), "/hosts: nie eine Adresse oder ein Port");
    check(get(r, "/nix").status == 404 && get(r, "/health", "POST").status == 405 &&
              get(r, "/hosts", "DELETE").status == 405,
          "unbekannte Seite 404, anderes als GET 405");

    // Ohne describe im Protokoll zeigt /hosts nichts: 404.
    lb::Registry<ToyBare> bare;
    lb::HttpRuntime rt;
    check(lb::route<ToyBare>(kHttpSpec, bare, rt, lb::HttpRequest{"GET", "/hosts"}, 1).status == 404 &&
              lb::route<ToyBare>(kHttpSpec, bare, rt, lb::HttpRequest{"GET", "/health"}, 1).status == 200,
          "Protokoll ohne describe: /hosts 404, /health geht");
}

RE_TEST(lobby_http_hosts_stay_below_4_kb) {
    lb::Config cfg;
    cfg.max_per_address = 600;
    cfg.max_sessions = 600;
    cfg.rate_burst = 1000;
    Registry r(cfg);
    for (uint64_t i = 1; i <= 512; ++i) send(r, kHost, reg(i, 2, 7, std::string(30, 'n')), 1);
    const lb::HttpResponse h = get(r, "/hosts");
    check(r.sessions().size() == 512 && h.body.size() < lb::kHttpMaxBody && has(h.body, "\"total\":512") &&
              has(h.body, "\"truncated\":true") && !has(h.body, "\"shown\":512"),
          "512 Sitzungen: Antwort unter 4 kB, abgeschnitten, Gesamtzahl bleibt");
    check(lb::http_wire(h).size() < 4096, "samt Kopf unter 4 kB");
}

// Einmal echt über TCP: Server auf 127.0.0.1 (UDP 47916, HTTP 47917), dazu kaputte, hängende und abgebrochene
// Verbindungen.
// Dead connections in the accept queue must not take the slots of a live one behind them (PLY-5818): one silent client
// holds a slot, seven aborted requests fill the rest, the eighth request still gets its answer.
RE_TEST(lobby_http_aborted_clients_do_not_crowd_out_a_live_one) {
    const uint32_t lo = 0x7f000001u;
    lb::HttpServer http;
    check(http.open(lo, 47918, nullptr), "HTTP-Port offen");
    double now = 0;
    const auto pump = [&] { http.pump(now, [](const lb::HttpRequest&) { return lb::HttpResponse(); }); };
    std::string silent, r;
    std::thread idle([&] { lb::http_exchange(lo, 47918, "", &silent, 10000); });
    for (int i = 0; i < 500 && http.connections() == 0; ++i) {
        pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(http.connections() == 1, "stumme Verbindung belegt einen Platz");
    for (size_t i = 0; i + 1 < lb::kHttpMaxConnections; ++i) {
        std::string ignored;
        lb::http_exchange(lo, 47918, "GET /health HTTP/1.1\r\n\r\n", &ignored, 1);
    }
    std::atomic<bool> done{false};
    std::thread live([&] {
        lb::http_exchange(lo, 47918, "GET /health HTTP/1.1\r\n\r\n", &r, 5000);
        done = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));  // no pump: everything waits in the accept queue
    for (int i = 0; i < 600 && !done; ++i) {
        pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    live.join();
    check(r.rfind("HTTP/1.1 200 OK", 0) == 0, "gültige Anfrage hinter abgebrochenen: 200, Antwort: \"" + r + "\"");
    check(http.connections() == 1, "nur die stumme Verbindung bleibt");
    now = lb::kHttpLifetime + 1;
    pump();
    idle.join();
    check(http.connections() == 0 && silent.empty(), "stumme Verbindung läuft ab");
}

RE_TEST(lobby_http_serves_over_tcp_and_survives_bad_clients) {
    const lb::ServerSpec spec{"toy-lobby", "Test", "TOY_LOBBY", 0, 0, "v1.2"};
    char a0[] = "toy-lobby", a1[] = "-bind", a2[] = "127.0.0.1", a3[] = "-port", a4[] = "47916", a5[] = "-http",
         a6[] = "127.0.0.1:47917", a7[] = "-quit", a8[] = "40", a9[] = "-status", a10[] = "0";
    char* argv[] = {a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10};
    int served = -1;
    std::thread server([&] { served = lb::serve<Toy>(spec, 11, argv); });
    const uint32_t lo = 0x7f000001u;
    const auto fetch = [&](const std::string& request, std::string* out) {
        bool ok = false;
        for (int i = 0; i < 20 && !ok; ++i) {
            ok = lb::http_exchange(lo, 47917, request, out, 3000);
            if (!ok) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return ok;
    };
    std::string r;
    check(fetch("GET /health HTTP/1.1\r\nHost: x\r\n\r\n", &r) && r.rfind("HTTP/1.1 200 OK", 0) == 0 &&
              has(r, "\"status\":\"ok\"") && has(r, "\"version\":\"v1.2\""),
          "GET /health über TCP");

    // Ein Host meldet sich per UDP an, /hosts zeigt ihn ohne Adresse.
    lb::UdpSocket udp;
    check(udp.open(lo, 0, nullptr), "Client-Socket");
    udp.send(lo, 47916, reg(77, 4, 9, "Echt"));
    uint32_t ip = 0;
    uint16_t port = 0;
    std::vector<uint8_t> data;
    check(udp.receive(&ip, &port, &data, 2000) && data.size() > 5 && data[5] == Toy::Registered,
          "UDP-Anmeldung beantwortet");
    check(fetch("GET /hosts HTTP/1.1\r\n\r\n", &r) && has(r, "\"name\":\"Echt\",\"players\":4") &&
              has(r, "\"total\":1") && !has(r, "127.0.0.1"),
          "GET /hosts über TCP: Host da, keine Adresse");
    check(fetch("GET /metrics HTTP/1.1\r\n\r\n", &r) && has(r, "gm_lobby_sessions 1") &&
              has(r, "gm_lobby_registered_total 1"),
          "GET /metrics über TCP");
    check(fetch("POST /health HTTP/1.1\r\n\r\n", &r) && has(r, " 405 ") && fetch("Quatsch\r\n\r\n", &r) &&
              has(r, " 400 "),
          "POST: 405, kein HTTP: 400");
    check(fetch("GET /" + std::string(2100, 'a') + " HTTP/1.1\r\n", &r) && has(r, " 431 "), "zu großer Kopf: 431");

    // Hängende Gegenstelle: verbindet, sendet nichts. Währenddessen antwortet UDP weiter, und nach 2 s ist sie zu.
    std::string hung;
    std::thread idle([&] { lb::http_exchange(lo, 47917, "", &hung, 4000); });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    lb::Options probe = lb::parse_options(spec, {"-bind", "127.0.0.1", "-port", "47916"});
    check(lb::health_check<Toy>(probe) == 0, "UDP antwortet, während eine HTTP-Verbindung hängt");
    // Abgebrochene Anfragen (Gegenstelle schließt, ohne zu lesen) dürfen den Server nicht beenden (SIGPIPE).
    for (int i = 0; i < 20; ++i) {
        std::string ignored;
        lb::http_exchange(lo, 47917, "GET /metrics HTTP/1.1\r\n\r\n", &ignored, 1);
    }
    check(lb::health_check<Toy>(probe) == 0, "UDP antwortet nach abgebrochenen Verbindungen");
    check(fetch("GET /health HTTP/1.1\r\n\r\n", &r), "HTTP nimmt nach abgebrochenen Verbindungen an");
    check(has(r, " 200 "), "GET /health nach abgebrochenen Verbindungen: 200, Antwort: \"" + r + "\"");
    idle.join();
    check(hung.empty(), "hängende Verbindung bekommt nichts und wird nach 2 s geschlossen");
    lb::detail::stop_flag() = 1;  // -quit 40 ist nur der Rückhalt, falls etwas hängt
    server.join();
    check(served == 0, "-quit beendet den Server mit 0");
}
