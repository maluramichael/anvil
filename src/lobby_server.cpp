// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Nicht-Template-Teil von re/lobby_server.h: Optionen, Adressen, Protokollzeilen, UDP-Socket (Winsock und POSIX).
#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cerrno>
#include <cstdlib>
#include <cstring>

#include "re/lobby_server.h"

namespace re::lobby {

namespace {

struct Setting {
    const char* suffix;  // Umgebung <PRÄFIX>_<suffix>
    const char* option;
    bool flag;
};
const Setting kSettings[] = {
    {"BIND", "-bind", false},
    {"PORT", "-port", false},
    {"EXPIRY", "-expiry", false},
    {"MAX_SESSIONS", "-max-sessions", false},
    {"MAX_PER_ADDRESS", "-max-per-address", false},
    {"RATE", "-rate", false},
    {"BURST", "-burst", false},
    {"STATUS", "-status", false},
    {"HTTP", "-http", false},
    {"LOG_ADDRESSES", "-log-addresses", true},
};

bool number(const std::vector<std::string>& args, size_t& i, double* out) {
    if (i + 1 >= args.size()) return false;
    char* end = nullptr;
    const double v = std::strtod(args[i + 1].c_str(), &end);
    if (args[i + 1].empty() || !end || *end != 0) return false;
    *out = v;
    ++i;
    return true;
}

}  // namespace

std::vector<std::string> collect_arguments(const ServerSpec& spec, int argc, char** argv) {
    std::vector<std::string> args;
    for (const Setting& s : kSettings) {
        const std::string name = std::string(spec.env_prefix) + "_" + s.suffix;
        const char* v = std::getenv(name.c_str());  // NOLINT(concurrency-mt-unsafe): vor allen Threads
        if (!v || !*v) continue;
        if (s.flag) {
            if (std::strcmp(v, "0") != 0) args.emplace_back(s.option);
        } else {
            args.emplace_back(s.option);
            args.emplace_back(v);
        }
    }
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    return args;
}

Options parse_options(const ServerSpec& spec, const std::vector<std::string>& args) {
    Options o;
    o.port = spec.default_port;
    o.status = spec.default_status;
    if (spec.report_game) o.cfg.report_game = spec.report_game;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        double v = 0;
        if (a == "-bind" && i + 1 < args.size()) {
            if (!parse_ipv4(args[++i], &o.bind_ip)) o.error = "-bind erwartet eine IPv4-Adresse (a.b.c.d)";
        } else if (a == "-port" && number(args, i, &v) && v >= 1 && v <= 65535) {
            o.port = uint16_t(v);
        } else if (a == "-expiry" && number(args, i, &v) && v >= 5) {
            o.cfg.expiry = v;
        } else if (a == "-max-sessions" && number(args, i, &v) && v >= 1) {
            o.cfg.max_sessions = size_t(v);
        } else if (a == "-max-per-address" && number(args, i, &v) && v >= 1) {
            o.cfg.max_per_address = size_t(v);
        } else if (a == "-rate" && number(args, i, &v) && v > 0) {
            o.cfg.rate_per_second = v;
        } else if (a == "-burst" && number(args, i, &v) && v >= 1) {
            o.cfg.rate_burst = v;
        } else if (a == "-status" && number(args, i, &v) && v >= 0) {
            o.status = v;
        } else if (a == "-http" && i + 1 < args.size()) {
            o.http = parse_endpoint(args[++i], &o.http_ip, &o.http_port);
            if (!o.http) o.error = "-http erwartet port oder ip:port";
        } else if (a == "-quit" && number(args, i, &v) && v > 0) {
            o.quit = v;
        } else if (a == "-health") {
            o.health = true;
        } else if (a == "-log-addresses") {
            o.log_addresses = true;
        } else if (a == "-h" || a == "-help" || a == "--help") {
            o.help = true;
        } else {
            o.error = "unbekannte oder unvollständige Option: " + a;
        }
        if (!o.error.empty()) return o;
    }
    // Die Hosts frischen mindestens dreimal je Ablaufzeit auf (re-sacredgold).
    if (o.cfg.refresh_seconds * 2 >= o.cfg.expiry)
        o.cfg.refresh_seconds = uint16_t(o.cfg.expiry / 3 < 2 ? 2 : o.cfg.expiry / 3);
    return o;
}

void print_usage(const ServerSpec& spec) {
    std::printf(
        "%s: %s\n"
        "  %s [-bind <ip>] [-port <n>] [-expiry <s>] [-max-sessions <n>] [-max-per-address <n>] [-rate <je s>]\n"
        "     [-burst <n>] [-status <s>] [-http <[ip:]port>] [-quit <s>] [-log-addresses] [-health] [-help]\n"
        "Vorgaben: 0.0.0.0, UDP %u, Ablauf 30 s, 512 Sitzungen, 4 je Adresse, 10 Anfragen je s (30 auf einmal),\n"
        "          Statuszeile alle %g s (0 aus). -health: Exit 0, wenn der Server hier die Liste beantwortet.\n"
        "          -http: zusätzlich HTTP (TCP) mit /health, /metrics, /hosts, nur GET; ohne die Option kein HTTP.\n"
        "Umgebung: %s_BIND, _PORT, _EXPIRY, _MAX_SESSIONS, _MAX_PER_ADDRESS, _RATE, _BURST, _STATUS, _HTTP,\n"
        "          _LOG_ADDRESSES (Optionen gehen vor)\n",
        spec.program, spec.summary, spec.program, unsigned(spec.default_port), spec.default_status, spec.env_prefix);
}

bool parse_ipv4(const std::string& text, uint32_t* ip) {
    uint32_t v = 0;
    int parts = 0;
    size_t i = 0;
    while (parts < 4) {
        if (i >= text.size() || text[i] < '0' || text[i] > '9') return false;
        uint32_t part = 0;
        size_t digits = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9' && digits < 4) {
            part = part * 10 + uint32_t(text[i++] - '0');
            ++digits;
        }
        if (part > 255 || digits > 3) return false;
        v = (v << 8) | part;
        if (++parts < 4) {
            if (i >= text.size() || text[i] != '.') return false;
            ++i;
        }
    }
    if (i != text.size()) return false;
    *ip = v;
    return true;
}

bool parse_endpoint(const std::string& text, uint32_t* ip, uint16_t* port) {
    const size_t colon = text.rfind(':');
    uint32_t addr = 0;
    std::string digits = text;
    if (colon != std::string::npos) {
        if (!parse_ipv4(text.substr(0, colon), &addr)) return false;
        digits = text.substr(colon + 1);
    }
    if (digits.empty() || digits.size() > 5) return false;
    uint32_t p = 0;
    for (const char c : digits) {
        if (c < '0' || c > '9') return false;
        p = p * 10 + uint32_t(c - '0');
    }
    if (p < 1 || p > 65535) return false;
    *ip = addr;
    *port = uint16_t(p);
    return true;
}

std::string ip_text(uint32_t ip) {
    return std::to_string(ip >> 24) + "." + std::to_string((ip >> 16) & 255) + "." + std::to_string((ip >> 8) & 255) +
           "." + std::to_string(ip & 255);
}

std::string show_address(uint32_t ip, uint16_t port, bool full) {
    if (full) return ip_text(ip) + ":" + std::to_string(port);
    // Letzter Teil unkenntlich: genug, um Hosts im Protokoll zu unterscheiden, ohne Adressen zu sammeln.
    const std::string s = ip_text(ip & 0xffffff00u);
    return s.substr(0, s.rfind('.')) + ".x:" + std::to_string(port);
}

void log_line(const std::string& msg) {
    char stamp[32];
    const std::time_t t = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);
    std::printf("%s %s\n", stamp, msg.c_str());
    std::fflush(stdout);
}

#ifdef _WIN32
using Native = SOCKET;
constexpr Native kNone = INVALID_SOCKET;
#else
using Native = int;
constexpr Native kNone = -1;
#endif

UdpSocket::~UdpSocket() {
    if (handle_ != -1) {
#ifdef _WIN32
        ::closesocket(Native(handle_));
#else
        ::close(Native(handle_));
#endif
    }
#ifdef _WIN32
    if (wsa_) WSACleanup();
#endif
}

bool UdpSocket::open(uint32_t ip, uint16_t port, std::string* error) {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        if (error) *error = "WSAStartup fehlgeschlagen";
        return false;
    }
    wsa_ = true;
#endif
    const Native s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == kNone) {
        if (error) *error = "kein UDP-Socket";
        return false;
    }
    handle_ = intptr_t(s);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(ip);
    a.sin_port = htons(port);
    if (::bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof(a)) != 0) {
        if (error) *error = "Port " + std::to_string(port) + " auf " + ip_text(ip) + " lässt sich nicht öffnen";
        return false;
    }
    return true;
}

uint16_t UdpSocket::local_port() const {
    sockaddr_in a{};
#ifdef _WIN32
    int len = sizeof(a);
#else
    socklen_t len = sizeof(a);
#endif
    if (handle_ == -1 || ::getsockname(Native(handle_), reinterpret_cast<sockaddr*>(&a), &len) != 0) return 0;
    return ntohs(a.sin_port);
}

void UdpSocket::send(uint32_t ip, uint16_t port, const std::vector<uint8_t>& data) {
    if (handle_ == -1) return;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(ip);
    a.sin_port = htons(port);
    ::sendto(Native(handle_), reinterpret_cast<const char*>(data.data()), int(data.size()), 0,
             reinterpret_cast<const sockaddr*>(&a), sizeof(a));
}

bool UdpSocket::receive(uint32_t* ip, uint16_t* port, std::vector<uint8_t>* data, int timeout_ms) {
    if (handle_ == -1) return false;
    const Native s = Native(handle_);
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    if (::select(int(s) + 1, &set, nullptr, nullptr, &tv) <= 0) return false;
    uint8_t buf[2048];
    sockaddr_in a{};
#ifdef _WIN32
    int len = sizeof(a);
#else
    socklen_t len = sizeof(a);
#endif
    const auto n =
        ::recvfrom(s, reinterpret_cast<char*>(buf), int(sizeof(buf)), 0, reinterpret_cast<sockaddr*>(&a), &len);
    if (n < 0) return false;  // Windows: ICMP "Port nicht erreichbar" einer früheren Sendung, einfach weiter
    *ip = ntohl(a.sin_addr.s_addr);
    *port = ntohs(a.sin_port);
    data->assign(buf, buf + n);
    return true;
}

// ---- HTTP-Port ------------------------------------------------------------------------------------------------

namespace {

bool would_block() {
#ifdef _WIN32
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINTR;
#endif
}

void close_native(intptr_t h) {
    if (h == -1) return;
#ifdef _WIN32
    ::closesocket(Native(h));
#else
    ::close(Native(h));
#endif
}

bool set_nonblocking(Native s) {
#ifdef _WIN32
    u_long on = 1;
    return ::ioctlsocket(s, FIONBIO, &on) == 0;
#else
    const int flags = ::fcntl(s, F_GETFL, 0);
    return flags >= 0 && ::fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

#if defined(MSG_NOSIGNAL)
constexpr int kSendFlags = MSG_NOSIGNAL;  // Linux: kein SIGPIPE bei geschlossener Gegenstelle
#else
constexpr int kSendFlags = 0;
#endif

const char* reason(int status) {
    switch (status) {
        case 200:
            return "OK";
        case 400:
            return "Bad Request";
        case 404:
            return "Not Found";
        case 405:
            return "Method Not Allowed";
        case 431:
            return "Request Header Fields Too Large";
        default:
            return "Error";
    }
}

std::string escape_label(const std::string& v) {
    std::string r;
    for (const char c : v) {
        if (c == '\\' || c == '"') r += '\\';
        if (c == '\n') {
            r += "\\n";
            continue;
        }
        r += c;
    }
    return r;
}

std::string number_text(double v) {
    char b[48];
    std::snprintf(b, sizeof(b), "%.3f", v < 0 ? 0 : v);
    return b;
}

}  // namespace

HeadState parse_request_head(const std::string& text, HttpRequest* out) {
    size_t end = text.find("\r\n\r\n");
    if (end == std::string::npos) end = text.find("\n\n");
    if (end == std::string::npos) return HeadState::Incomplete;
    const size_t eol = text.find_first_of("\r\n");
    const std::string line = text.substr(0, eol);
    const size_t a = line.find(' ');
    const size_t b = a == std::string::npos ? a : line.find(' ', a + 1);
    if (a == std::string::npos || b == std::string::npos || a == 0 || line.compare(b + 1, 5, "HTTP/") != 0)
        return HeadState::Bad;
    out->method = line.substr(0, a);
    std::string target = line.substr(a + 1, b - a - 1);
    const size_t q = target.find_first_of("?#");
    if (q != std::string::npos) target.resize(q);
    if (target.empty() || target[0] != '/') return HeadState::Bad;
    out->path = target;
    return HeadState::Ok;
}

std::string http_wire(const HttpResponse& r) {
    std::string w = "HTTP/1.1 " + std::to_string(r.status) + " " + reason(r.status) + "\r\n";
    w += "Content-Type: " + r.content_type + "\r\n";
    w += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
    w += "Cache-Control: no-store\r\nConnection: close\r\n";
    if (r.status == 405) w += "Allow: GET\r\n";
    w += "\r\n" + r.body;
    return w;
}

std::string json_string(const std::string& text) {
    static const char* hex = "0123456789abcdef";
    std::string r = "\"";
    const auto* p = reinterpret_cast<const unsigned char*>(text.data());
    const size_t n = text.size();
    for (size_t i = 0; i < n;) {
        const unsigned char c = p[i];
        if (c < 0x80) {
            if (c == '"' || c == '\\') {
                r += '\\';
                r += char(c);
            } else if (c < 0x20) {
                r += "\\u00";
                r += hex[c >> 4];
                r += hex[c & 15];
            } else {
                r += char(c);
            }
            ++i;
            continue;
        }
        // UTF-8 prüfen (kürzeste Form, keine Ersatzzeichen, höchstens U+10FFFF); sonst U+FFFD für das eine Byte.
        size_t len = 0;
        uint32_t cp = 0;
        if (c >= 0xc2 && c <= 0xdf) {
            len = 2;
            cp = c & 0x1f;
        } else if (c >= 0xe0 && c <= 0xef) {
            len = 3;
            cp = c & 0x0f;
        } else if (c >= 0xf0 && c <= 0xf4) {
            len = 4;
            cp = c & 0x07;
        }
        bool ok = len != 0 && i + len <= n;
        for (size_t k = 1; ok && k < len; ++k) {
            if ((p[i + k] & 0xc0) != 0x80) ok = false;
            cp = (cp << 6) | (p[i + k] & 0x3f);
        }
        const bool overlong_or_surrogate = len == 3 && (cp < 0x800 || (cp >= 0xd800 && cp <= 0xdfff));
        const bool bad_four = len == 4 && (cp < 0x10000 || cp > 0x10ffff);
        if (ok && (overlong_or_surrogate || bad_four)) ok = false;
        if (ok) {
            r.append(text, i, len);
            i += len;
        } else {
            r += "\\ufffd";
            ++i;
        }
    }
    return r + "\"";
}

std::string render_health(const ServerSpec& spec, size_t sessions, double uptime) {
    return "{\"status\":\"ok\",\"program\":" + json_string(spec.program) +
           ",\"version\":" + json_string(spec.version && *spec.version ? spec.version : "unknown") +
           ",\"sessions\":" + std::to_string(sessions) + ",\"uptime_seconds\":" + std::to_string(int64_t(uptime)) + "}";
}

std::string render_metrics(const ServerSpec& spec, const Stats& s, size_t sessions, double uptime,
                           double since_valid_packet) {
    std::string m;
    const auto gauge = [&](const char* name, const char* help, const std::string& value) {
        m += std::string("# HELP ") + name + " " + help + "\n# TYPE " + name + " gauge\n" + name + " " + value + "\n";
    };
    const auto counter = [&](const char* name, const char* help, uint64_t value) {
        m += std::string("# HELP ") + name + " " + help + "\n# TYPE " + name + " counter\n" + name + " " +
             std::to_string(value) + "\n";
    };
    gauge("gm_lobby_sessions", "Sitzungen in der Liste.", std::to_string(sessions));
    counter("gm_lobby_requests_total", "Datagramme seit dem Start (auch verworfene).", s.requests);
    counter("gm_lobby_lists_total", "Listenanfragen.", s.lists);
    counter("gm_lobby_joins_total", "Beitrittsanfragen.", s.joins);
    counter("gm_lobby_dropped_rate_total", "Wegen des Rate-Limits verworfen.", s.rate_limited);
    counter("gm_lobby_dropped_malformed_total", "Fremd oder kaputt verworfen.", s.malformed);
    counter("gm_lobby_registered_total", "Neue Sitzungen.", s.registered);
    counter("gm_lobby_expired_total", "Abgelaufene Sitzungen.", s.expired);
    counter("gm_lobby_refused_total", "Mit Ablehnung beantwortete Anfragen.", s.refused);
    gauge("gm_lobby_seconds_since_last_packet",
          "Sekunden seit dem letzten gültigen Paket (vor dem ersten: seit dem Start).",
          number_text(since_valid_packet));
    gauge("gm_lobby_uptime_seconds", "Sekunden seit dem Start.", number_text(uptime));
    m += "# HELP gm_lobby_info Programm und Version.\n# TYPE gm_lobby_info gauge\ngm_lobby_info{program=\"" +
         escape_label(spec.program) + "\",version=\"" +
         escape_label(spec.version && *spec.version ? spec.version : "unknown") + "\"} 1\n";
    return m;
}

std::string render_match_metrics(const match::Totals& t) {
    std::string m;
    const auto type = [&](const char* name, const char* kind) {
        m += std::string("# TYPE ") + name + " " + kind + "\n";
    };
    const auto line = [&](const std::string& name, uint64_t v) { m += name + " " + std::to_string(v) + "\n"; };
    const char* const ended[] = {"finished", "host_left", "connection_lost"};
    const char* const system[] = {"windows", "macos", "linux"};
    const auto labels = [&](const match::Totals::Key& k) {
        return "mode=\"" + escape_label(k.mode) + "\",version=\"" + escape_label(k.version) + "\",players=\"" +
               (k.players > 8 ? "9+" : std::to_string(k.players)) + "\",system=\"" + system[size_t(k.system)] + "\"";
    };
    type("gm_match_total", "counter");
    for (const auto& s : t.series())
        for (size_t i = 0; i < 3; ++i)
            if (s.second.ended[i])
                line("gm_match_total{" + labels(s.first) + ",ended=\"" + ended[i] + "\"}", s.second.ended[i]);
    using Sum = std::pair<const char*, uint64_t match::Totals::Series::*>;
    for (const Sum& sum : {Sum{"gm_match_minutes_sum", &match::Totals::Series::minutes},
                           Sum{"gm_match_ping_ms_sum", &match::Totals::Series::ping},
                           Sum{"gm_match_ping95_ms_sum", &match::Totals::Series::ping95},
                           Sum{"gm_match_lost_percent_sum", &match::Totals::Series::lost}}) {
        type(sum.first, "counter");
        for (const auto& s : t.series())
            line(std::string(sum.first) + "{" + labels(s.first) + "}", s.second.*sum.second);
    }
    using Chart = std::pair<const char*, const match::Histogram*>;
    for (const Chart& c : {Chart{"gm_match_duration_minutes", &t.minutes}, Chart{"gm_match_ping_ms", &t.ping},
                           Chart{"gm_match_worst_ping_ms", &t.ping95}, Chart{"gm_match_loss_percent", &t.lost}}) {
        const std::string name = c.first;
        type(c.first, "histogram");
        for (size_t i = 0; i < c.second->limits.size(); ++i)
            line(name + "_bucket{le=\"" + std::to_string(c.second->limits[i]) + "\"}", c.second->below[i]);
        line(name + "_bucket{le=\"+Inf\"}", c.second->count);
        line(name + "_sum", c.second->sum);
        line(name + "_count", c.second->count);
    }
    type("gm_match_dropped_total", "counter");
    line("gm_match_dropped_total{why=\"rate\"}", t.dropped_rate);
    line("gm_match_dropped_total{why=\"invalid\"}", t.dropped_invalid);
    return m;
}

HttpServer::~HttpServer() {
    for (Conn& c : conns_) close_native(c.fd);
    close_native(listener_);
#ifdef _WIN32
    if (wsa_) WSACleanup();
#endif
}

bool HttpServer::open(uint32_t ip, uint16_t port, std::string* error) {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        if (error) *error = "WSAStartup fehlgeschlagen";
        return false;
    }
    wsa_ = true;
#endif
    const Native s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kNone) {
        if (error) *error = "kein TCP-Socket";
        return false;
    }
    listener_ = intptr_t(s);
#ifndef _WIN32
    const int on = 1;  // schneller Neustart; unter Windows würde das fremde Bindungen erlauben
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&on), sizeof(on));
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(ip);
    a.sin_port = htons(port);
    if (::bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof(a)) != 0 || ::listen(s, 8) != 0 ||
        !set_nonblocking(s)) {
        if (error) *error = "HTTP-Port " + std::to_string(port) + " auf " + ip_text(ip) + " lässt sich nicht öffnen";
        close_native(listener_);
        listener_ = -1;
        return false;
    }
    return true;
}

uint16_t HttpServer::local_port() const {
    sockaddr_in a{};
#ifdef _WIN32
    int len = sizeof(a);
#else
    socklen_t len = sizeof(a);
#endif
    if (listener_ == -1 || ::getsockname(Native(listener_), reinterpret_cast<sockaddr*>(&a), &len) != 0) return 0;
    return ntohs(a.sin_port);
}

void HttpServer::pump(double now, const Handler& handler) {
    if (listener_ == -1) return;
    // At most kHttpMaxConnections at once. When the slots are full, the accepted ones are served first: finished and
    // aborted requests free their slot, so they cannot crowd out a live request behind them in the accept queue.
    // Only what still finds no slot after that is closed at once.
    for (int budget = 16; budget > 0; --budget) {
        if (conns_.size() >= kHttpMaxConnections) serve_connections(now, handler);
        if (!accept_one(now)) break;
    }
    serve_connections(now, handler);
}

bool HttpServer::accept_one(double now) {
    const Native c = ::accept(Native(listener_), nullptr, nullptr);
    if (c == kNone) return false;
    if (conns_.size() >= kHttpMaxConnections || !set_nonblocking(c)) {
        close_native(intptr_t(c));
        return true;
    }
#ifdef SO_NOSIGPIPE
    const int on = 1;  // macOS und BSD: kein SIGPIPE
    ::setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, reinterpret_cast<const char*>(&on), sizeof(on));
#endif
    Conn conn;
    conn.fd = intptr_t(c);
    conn.deadline = now + kHttpLifetime;
    conns_.push_back(std::move(conn));
    return true;
}

void HttpServer::serve_connections(double now, const Handler& handler) {
    for (size_t i = 0; i < conns_.size();) {
        Conn& c = conns_[i];
        bool drop = now > c.deadline;
        if (!drop && !c.answered) {
            char buf[512];
            for (;;) {
                const auto n = ::recv(Native(c.fd), buf, int(sizeof(buf)), 0);
                if (n > 0) {
                    c.in.append(buf, size_t(n));
                    if (c.in.size() > kHttpMaxHead + sizeof(buf)) break;
                    continue;
                }
                if (n == 0 || !would_block()) drop = true;  // Gegenstelle zu oder Fehler
                break;
            }
            if (!drop) {
                HttpRequest req;
                HttpResponse res;
                HeadState st = parse_request_head(c.in, &req);
                if (st == HeadState::Incomplete && c.in.size() > kHttpMaxHead) {
                    res.status = 431;
                    res.body = "{\"error\":\"Anfrage zu groß\"}";
                    c.out = http_wire(res);
                    c.answered = true;
                } else if (st == HeadState::Bad) {
                    res.status = 400;
                    res.body = "{\"error\":\"keine Anfrage\"}";
                    c.out = http_wire(res);
                    c.answered = true;
                } else if (st == HeadState::Ok) {
                    res = handler(req);
                    if (res.body.size() > (req.path == "/metrics" ? kHttpMaxMetrics : kHttpMaxBody)) {
                        res.status = 503;
                        res.body = "{\"error\":\"Antwort zu groß\"}";
                    }
                    c.out = http_wire(res);
                    c.answered = true;
                }
            }
        }
        if (!drop && c.answered) {
            while (c.sent < c.out.size()) {
                const auto n = ::send(Native(c.fd), c.out.data() + c.sent, int(c.out.size() - c.sent), kSendFlags);
                if (n > 0) {
                    c.sent += size_t(n);
                    continue;
                }
                if (!would_block()) drop = true;
                break;
            }
            if (c.sent >= c.out.size()) drop = true;  // fertig: kein Keep-Alive
        }
        if (drop) {
            if (c.answered && c.sent >= c.out.size()) {
#ifdef _WIN32
                ::shutdown(Native(c.fd), SD_SEND);
#else
                ::shutdown(Native(c.fd), SHUT_WR);
#endif
            }
            close_native(c.fd);
            conns_.erase(conns_.begin() + std::ptrdiff_t(i));
        } else {
            ++i;
        }
    }
}

bool http_exchange(uint32_t ip, uint16_t port, const std::string& request, std::string* response, int timeout_ms) {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
#endif
    bool ok = false;
    const Native s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s != kNone) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(ip);
        a.sin_port = htons(port);
        if (::connect(s, reinterpret_cast<const sockaddr*>(&a), sizeof(a)) == 0) {
            ok = true;
            response->clear();
            if (!request.empty()) ::send(s, request.data(), int(request.size()), kSendFlags);
            for (;;) {
                fd_set set;
                FD_ZERO(&set);
                FD_SET(s, &set);
                timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
                if (::select(int(s) + 1, &set, nullptr, nullptr, &tv) <= 0) break;
                char buf[1024];
                const auto n = ::recv(s, buf, int(sizeof(buf)), 0);
                if (n <= 0) break;
                response->append(buf, size_t(n));
            }
        }
        close_native(intptr_t(s));
    }
#ifdef _WIN32
    WSACleanup();
#endif
    return ok;
}

}  // namespace re::lobby
