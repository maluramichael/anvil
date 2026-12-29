// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
//
// Programmrahmen eines Lobby-Servers: die Schleife um einen UDP-Socket und re::lobby::
// Registry<P>. Das Spiel schreibt nur sein Protokoll P (re/lobby.h) und eine main:
//     int main(int argc, char** argv) { return re::lobby::serve<MyProtocol>(kSpec, argc, argv); }
//
//   <programm> [-bind <ip>] [-port <n>] [-expiry <s>] [-max-sessions <n>] [-max-per-address <n>] [-rate <je s>]
//              [-burst <n>] [-status <s>] [-http <[ip:]port>] [-quit <s>] [-log-addresses] [-health] [-help]
// Jede Option auch als Umgebungsvariable <PRÄFIX>_BIND, _PORT, _EXPIRY, _MAX_SESSIONS, _MAX_PER_ADDRESS, _RATE, _BURST,
// _STATUS, _HTTP, _LOG_ADDRESSES (gesetzt und nicht "0"); die Kommandozeile geht vor. Ungültige Werte beenden mit 2.
// -health fragt den Server auf dieser Maschine (Bind-Adresse, bei 0.0.0.0 127.0.0.1) nach der Liste und endet mit 0 bei
// Antwort binnen 2 s, sonst 1: Gesundheitsprüfung im Image ohne Shell. Protokoll nach stdout; Adressen nur mit
// -log-addresses vollständig, sonst mit unkenntlich gemachtem letzten Teil. Nichts auf der Platte.
// ServerSpec::report_game turns on the match reports: counted into gm_match_*, never stored or logged one by one.
//
// -http öffnet zusätzlich einen kleinen HTTP-Port (TCP, Standard aus), nur GET, jede Antwort unter 4 kB, kein
// Keep-Alive, gleiche Schleife (kein Thread, nichts blockiert die UDP-Anfragen: Verbindungen sind nicht blockierend,
// höchstens 8, jede lebt höchstens 2 s). Gedacht für ein internes Netz (Compose, Monitoring), nicht zum
// Veröffentlichen:
//   GET /health   200 {"status":"ok","program":...,"version":...,"sessions":n,"uptime_seconds":n}
//   GET /metrics  Prometheus-Text: gm_lobby_sessions, gm_lobby_requests_total, gm_lobby_lists_total,
//                 gm_lobby_joins_total, gm_lobby_dropped_rate_total, gm_lobby_dropped_malformed_total (die Namen
//                 sind fest, Dashboards verlassen sich darauf), dazu _registered_, _expired_, _refused_total,
//                 gm_lobby_seconds_since_last_packet (gültig = nicht verworfen; vor dem ersten Paket seit dem Start),
//                 gm_lobby_uptime_seconds, gm_lobby_info{program,version}. Ohne Label "game": das setzt der Abruf.
//                 With report_game also gm_match_* (docs/match-report.md), which may take the answer past 4 kB.
//   GET /hosts    JSON der Liste ohne Adressen. Welche Felder ein Host zeigt, bestimmt allein das Protokoll mit
//                 static void describe(const Info&, std::vector<re::lobby::HostField>*) (fehlt es: 404). Der Kern
//                 setzt age_seconds dazu und maskiert Text selbst (JSON, UTF-8). Zu viele Einträge: truncated.
// The status line "Stand: ..." is only for people reading the log. Monitoring gets the metrics from GET /metrics.
#pragma once
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "re/lobby.h"

namespace re::lobby {

struct ServerSpec {
    const char* program;           // Name im Protokoll und in -help, z. B. "nfsu-lobby"
    const char* summary;           // eine Zeile für -help
    const char* env_prefix;        // z. B. "NFSU_LOBBY"
    uint16_t default_port;         // z. B. 26191
    double default_status;         // Sekunden zwischen Statuszeilen, 0 aus
    const char* version = "";      // für /health und /metrics, z. B. aus dem Build; leer: "unknown"
    const char* report_game = "";  // game id of its match reports ("nfsu"), empty: none are counted
};

struct Options {
    Config cfg;
    uint32_t bind_ip = 0;  // 0.0.0.0
    uint16_t port = 0;
    double status = 0, quit = 0;
    bool http = false;  // -http gesetzt
    uint32_t http_ip = 0;
    uint16_t http_port = 0;
    bool log_addresses = false, health = false, help = false;
    std::string error;  // nicht leer: Aufruf falsch, Exitcode 2
};

// Optionen aus der Umgebung (<PRÄFIX>_...), danach die der Kommandozeile.
std::vector<std::string> collect_arguments(const ServerSpec& spec, int argc, char** argv);
// Reine Funktion, ohne Socket prüfbar.
Options parse_options(const ServerSpec& spec, const std::vector<std::string>& args);
void print_usage(const ServerSpec& spec);

bool parse_ipv4(const std::string& text, uint32_t* ip);
// "port" (alle Adressen) oder "a.b.c.d:port" (Port 1 bis 65535).
bool parse_endpoint(const std::string& text, uint32_t* ip, uint16_t* port);
std::string ip_text(uint32_t ip);
// a.b.c.d:port, ohne full mit unkenntlich gemachtem letzten Teil: a.b.c.x:port.
std::string show_address(uint32_t ip, uint16_t port, bool full);
// Zeile mit Zeitstempel nach stdout, sofort geschrieben.
void log_line(const std::string& msg);

// UDP über IPv4, Winsock oder POSIX; nur für den Rahmen.
class UdpSocket {
public:
    UdpSocket() = default;
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    ~UdpSocket();
    bool open(uint32_t ip, uint16_t port, std::string* error);
    uint16_t local_port() const;
    void send(uint32_t ip, uint16_t port, const std::vector<uint8_t>& data);
    // Wartet höchstens timeout_ms auf ein Datagramm.
    bool receive(uint32_t* ip, uint16_t* port, std::vector<uint8_t>* data, int timeout_ms);

private:
    intptr_t handle_ = -1;
    [[maybe_unused]] bool wsa_ = false;  // nur unter Windows (WSAStartup)
};

namespace detail {
inline volatile std::sig_atomic_t g_stop = 0;  // NOLINT: Signalbehandler
inline void on_signal(int) {
    g_stop = 1;
}
inline double clock_seconds() {
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}
}  // namespace detail

// ---- HTTP-Port (-http) ----------------------------------------------------------------------------------------

struct HttpRequest {
    std::string method, path;  // path ohne Query
};
struct HttpResponse {
    int status = 200;
    std::string content_type = "application/json";
    std::string body;
};
enum class HeadState { Incomplete, Ok, Bad };

constexpr size_t kHttpMaxHead = 2048;      // größer ist keine Anfrage an uns (431)
constexpr size_t kHttpMaxBody = 4000;      // Antworten bleiben unter 4 kB samt Kopf
constexpr size_t kHttpMaxMetrics = 96000;  // /metrics only: the series of the match reports
constexpr size_t kHttpMaxConnections = 8;  // more are closed at once, after finished and aborted ones made room
constexpr double kHttpLifetime = 2.0;      // Sekunden je Verbindung, dann zu (hängende Gegenstellen)

// Liest Methode und Pfad (ohne Query) aus dem Anfragekopf. Incomplete: noch kein Leerzeilenende.
HeadState parse_request_head(const std::string& text, HttpRequest* out);
// Statuszeile, Kopf und Inhalt als Bytes (Connection: close, Content-Length, kein Zwischenspeichern).
std::string http_wire(const HttpResponse& r);
// Text als JSON-Zeichenkette mit Anführungszeichen: Steuerzeichen und \ " maskiert, kaputtes UTF-8 wird zu U+FFFD.
std::string json_string(const std::string& text);
std::string render_health(const ServerSpec& spec, size_t sessions, double uptime);
// gm_match_* of GET /metrics, see docs/match-report.md.
std::string render_match_metrics(const match::Totals& totals);
std::string render_metrics(const ServerSpec& spec, const Stats& stats, size_t sessions, double uptime,
                           double since_valid_packet);

// Ein Feld eines Hosts in /hosts. Das Protokoll liefert Name und Wert, der Kern maskiert.
struct HostField {
    std::string name, text;
    int64_t number = 0;
    bool is_number = false;
    static HostField Text(std::string name, std::string value) {
        HostField f;
        f.name = std::move(name);
        f.text = std::move(value);
        return f;
    }
    static HostField Number(std::string name, int64_t value) {
        HostField f;
        f.name = std::move(name);
        f.number = value;
        f.is_number = true;
        return f;
    }
};

namespace detail {
// Hat P die optionale Funktion describe(const Info&, std::vector<HostField>*)?
template <class P, class = void>
struct has_describe : std::false_type {};
template <class P>
struct has_describe<P, decltype(void(P::describe(std::declval<const typename P::Info&>(),
                                                 std::declval<std::vector<HostField>*>())))> : std::true_type {};
}  // namespace detail

// Nicht blockierender HTTP-Server für die Schleife des Servers: pump() nimmt Verbindungen an, liest, antwortet und
// schließt, ohne je zu warten. Nur eine Anfrage je Verbindung.
class HttpServer {
public:
    using Handler = std::function<HttpResponse(const HttpRequest&)>;
    HttpServer() = default;
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;
    ~HttpServer();
    bool open(uint32_t ip, uint16_t port, std::string* error);
    bool is_open() const { return listener_ != -1; }
    uint16_t local_port() const;
    void pump(double now, const Handler& handler);
    size_t connections() const { return conns_.size(); }

private:
    struct Conn {
        intptr_t fd = -1;
        double deadline = 0;
        std::string in, out;
        size_t sent = 0;
        bool answered = false;
    };
    bool accept_one(double now);  // false: nobody waits; without a free slot the connection is closed at once
    void serve_connections(double now, const Handler& handler);
    intptr_t listener_ = -1;
    [[maybe_unused]] bool wsa_ = false;  // nur unter Windows (WSAStartup)
    std::vector<Conn> conns_;
};

// Eine blockierende Anfrage an einen HTTP-Server (Tests und Prüfungen): schickt request (roh) und liest bis zum
// Schließen oder timeout_ms. false: keine Verbindung.
bool http_exchange(uint32_t ip, uint16_t port, const std::string& request, std::string* response, int timeout_ms);

struct HttpRuntime {
    double start = 0;        // Sekunden der Uhr beim Start
    double last_valid = -1;  // Zeit des letzten Datagramms, das weder verworfen noch gedrosselt wurde; -1: noch keines
};

template <class P>
std::string hosts_json(const ServerSpec& spec, const Registry<P>& reg, double now) {
    const auto& list = reg.sessions();
    std::string items;
    size_t shown = 0;
    std::vector<HostField> fields;
    for (const Session<P>& s : list) {
        fields.clear();
        P::describe(s.info, &fields);
        const double age = now - s.created;
        std::string item = "{\"age_seconds\":" + std::to_string(age < 0 ? 0 : int64_t(age));
        for (const HostField& f : fields) {
            if (f.name == "age_seconds") continue;
            item += "," + json_string(f.name) + ":" + (f.is_number ? std::to_string(f.number) : json_string(f.text));
        }
        item += "}";
        if (items.size() + item.size() + 200 > kHttpMaxBody) break;  // 200: Kopf der Antwort
        if (shown) items += ",";
        items += item;
        ++shown;
    }
    return "{\"program\":" + json_string(spec.program) + ",\"total\":" + std::to_string(list.size()) +
           ",\"shown\":" + std::to_string(shown) + ",\"truncated\":" + (shown < list.size() ? "true" : "false") +
           ",\"hosts\":[" + items + "]}";
}

// Ohne describe in P zeigt /hosts nichts: 404 (die Wahl liegt in den Überladungen, nicht in einer Bedingung).
template <class P>
HttpResponse hosts_page(const ServerSpec&, const Registry<P>&, double, std::false_type) {
    HttpResponse r;
    r.status = 404;
    r.body = "{\"error\":\"unbekannt\"}";
    return r;
}
template <class P>
HttpResponse hosts_page(const ServerSpec& spec, const Registry<P>& reg, double now, std::true_type) {
    HttpResponse res;
    res.body = hosts_json<P>(spec, reg, now);
    return res;
}

// Die drei Seiten. Reine Funktion über der Liste: ohne Socket prüfbar.
template <class P>
HttpResponse route(const ServerSpec& spec, const Registry<P>& reg, const HttpRuntime& rt, const HttpRequest& req,
                   double now) {
    HttpResponse r;
    if (req.method != "GET") {
        r.status = 405;
        r.body = "{\"error\":\"nur GET\"}";
        return r;
    }
    const double uptime = now - rt.start;
    if (req.path == "/health") {
        r.body = render_health(spec, reg.sessions().size(), uptime);
    } else if (req.path == "/metrics") {
        r.content_type = "text/plain; version=0.0.4; charset=utf-8";
        r.body = render_metrics(spec, reg.stats(), reg.sessions().size(), uptime,
                                now - (rt.last_valid < 0 ? rt.start : rt.last_valid));
        if (!reg.config().report_game.empty()) r.body += render_match_metrics(reg.matches());
    } else if (req.path == "/hosts") {
        r = hosts_page<P>(spec, reg, now, std::integral_constant<bool, detail::has_describe<P>::value>());
    } else {
        r.status = 404;
        r.body = "{\"error\":\"unbekannt\"}";
    }
    return r;
}

template <class P>
int health_check(const Options& o) {
    // Ziel: die Bind-Adresse des Servers, bei 0.0.0.0 die eigene Maschine (127.0.0.1). Der eigene Socket hört auf
    // 127.0.0.1, außer das Ziel ist keine Loopback-Adresse (sonst ginge die Anfrage nicht hinaus).
    const uint32_t target = o.bind_ip ? o.bind_ip : 0x7f000001u;
    const bool loopback = (target >> 24) == 127;
    UdpSocket sock;
    if (!sock.open(loopback ? 0x7f000001u : 0, 0, nullptr)) return 1;
    const auto nonce = uint32_t(std::time(nullptr)) ^ 0x52454c42u;
    sock.send(target, o.port, P::health_request(nonce));
    const double until = detail::clock_seconds() + 2.0;
    uint32_t ip = 0;
    uint16_t port = 0;
    std::vector<uint8_t> data;
    while (detail::clock_seconds() < until)
        if (sock.receive(&ip, &port, &data, 100) && P::health_reply(data.data(), data.size(), nonce)) return 0;
    return 1;
}

template <class P>
int serve(const ServerSpec& spec, int argc, char** argv) {
    const Options o = parse_options(spec, collect_arguments(spec, argc, argv));
    if (!o.error.empty()) {
        std::fprintf(stderr, "%s\n", o.error.c_str());
        print_usage(spec);
        return 2;
    }
    if (o.help) {
        print_usage(spec);
        return 0;
    }
    if (o.health) return health_check<P>(o);

    UdpSocket sock;
    std::string err;
    if (!sock.open(o.bind_ip, o.port, &err)) {
        std::fprintf(stderr, "%s: %s\n", spec.program, err.c_str());
        return 1;
    }
    detail::g_stop = 0;
    std::signal(SIGINT, detail::on_signal);
    std::signal(SIGTERM, detail::on_signal);
    log_line(std::string(spec.program) + " hört auf UDP " + ip_text(o.bind_ip) + ":" +
             std::to_string(sock.local_port()) + " (Ablauf " + std::to_string(int(o.cfg.expiry)) + " s)");

    HttpServer http;
    if (o.http) {
        if (!http.open(o.http_ip, o.http_port, &err)) {
            std::fprintf(stderr, "%s: %s\n", spec.program, err.c_str());
            return 1;
        }
        log_line(std::string(spec.program) + " hört auf HTTP " + ip_text(o.http_ip) + ":" +
                 std::to_string(http.local_port()));
    }

    Registry<P> reg(o.cfg);
    std::vector<typename P::Datagram> out;
    typename P::Datagram in;
    const double start = detail::clock_seconds();
    double last_expire = start, last_status = start;
    HttpRuntime rt;
    rt.start = start;
    // Mit HTTP öfter aufwachen, damit Anfragen nicht bis zu 250 ms warten.
    const int wait_ms = o.http ? 40 : 250;
    while (!detail::g_stop) {
        uint32_t ip = 0;
        uint16_t port = 0;
        const bool got = sock.receive(&ip, &port, &in.data, wait_ms);
        const double now = detail::clock_seconds();
        if (o.quit > 0 && now - start > o.quit) break;
        if (got) {
            in.addr.ip = ip;
            in.addr.port = port;
            out.clear();
            const size_t before = reg.sessions().size();
            const Stats was = reg.stats();
            reg.handle(in, now, &out);
            if (reg.stats().malformed == was.malformed && reg.stats().rate_limited == was.rate_limited)
                rt.last_valid = now;
            for (const auto& d : out) sock.send(d.addr.ip, d.addr.port, d.data);
            if (reg.sessions().size() != before)
                log_line(std::string(reg.sessions().size() > before ? "Sitzung angemeldet von "
                                                                    : "Sitzung abgemeldet von ") +
                         show_address(ip, port, o.log_addresses) + " (" + std::to_string(reg.sessions().size()) +
                         " in der Liste)");
        }
        if (now - last_expire >= 1.0) {
            last_expire = now;
            const uint64_t ex = reg.stats().expired;
            reg.expire(now);
            if (reg.stats().expired != ex)
                log_line(std::to_string(reg.stats().expired - ex) + " Sitzung(en) abgelaufen, " +
                         std::to_string(reg.sessions().size()) + " in der Liste");
        }
        if (o.http) http.pump(now, [&](const HttpRequest& req) { return route<P>(spec, reg, rt, req, now); });
        if (o.status > 0 && now - last_status >= o.status) {
            last_status = now;
            const Stats& s = reg.stats();
            log_line("Stand: " + std::to_string(reg.sessions().size()) + " Sitzungen, Anfragen " +
                     std::to_string(s.requests) + ", Listen " + std::to_string(s.lists) + ", Beitritte " +
                     std::to_string(s.joins) + ", verworfen " + std::to_string(s.rate_limited) + " (Rate) " +
                     std::to_string(s.malformed) + " (kaputt)");
        }
    }
    log_line(std::string(spec.program) + " beendet");
    return 0;
}

}  // namespace re::lobby
