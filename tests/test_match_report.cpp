// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The anonymous match report: record and packet, the sender over real UDP on this computer, the receiver in the lobby
// core with its metrics, and the controls of the launcher.
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "lantern.h"
#include "re/match_sender.h"
#include "re/test.h"
#include "toy_lobby.h"

using re::test::check;
using namespace re::match;
namespace toy = re::lobby_test;

namespace {

Record sample() {
    Record r;
    r.game = "toy";
    r.version = "1.2.0";
    r.mode = "circuit";
    r.players = 4;
    r.duration_seconds = 7 * 60 + 31;
    r.ping_ms = 43;
    r.ping95_ms = 88;
    r.lost_percent = 1;
    r.ending = Ending::HostLeft;
    r.system = System::Linux;
    return r;
}

Record decoded(const std::vector<uint8_t>& packet) {
    Record r;
    check(decode(packet.data(), packet.size(), &r), "the packet decodes");
    return r;
}

bool decodes(const std::vector<uint8_t>& packet) {
    Record r;
    return decode(packet.data(), packet.size(), &r);
}

constexpr uint32_t kLoopback = 0x7f000001u;

// Everything that reaches the server within a moment.
std::vector<std::vector<uint8_t>> drain(re::lobby::UdpSocket& server, uint16_t* from = nullptr) {
    std::vector<std::vector<uint8_t>> packets;
    uint32_t ip = 0;
    uint16_t port = 0;
    std::vector<uint8_t> data;
    while (server.receive(&ip, &port, &data, 100)) {
        packets.push_back(data);
        if (from) *from = port;
    }
    return packets;
}

struct Registry : re::lobby::Registry<toy::Toy> {
    static re::lobby::Config config(const char* game) {
        re::lobby::Config c;
        c.report_game = game;
        return c;
    }
    explicit Registry(const char* game = "toy") : re::lobby::Registry<toy::Toy>(config(game)) {}

    std::vector<toy::Toy::Datagram> send(const std::vector<uint8_t>& data, double now = 0, uint32_t ip = 0x0a000001u) {
        toy::Toy::Datagram in;
        in.addr.ip = ip;
        in.addr.port = 4000;
        in.data = data;
        std::vector<toy::Toy::Datagram> out;
        handle(in, now, &out);
        return out;
    }
};

struct Silent : re::launcher::View {
    void refresh() override {}
    void show(const std::string&, const std::string&) override {}
    void message(re::launcher::Severity, const std::string&) override {}
    int ask(const std::string&, const std::vector<std::string>&, int fallback) override { return fallback; }
    std::string pick(re::launcher::PathKind, const std::string&, const std::string&, const std::string&) override {
        return {};
    }
    bool screenshot(const std::string&) override { return false; }
    void close() override {}
};

}  // namespace

RE_TEST(match_report_rounds_and_cuts_every_field_to_its_limits) {
    const Record r = decoded(encode(sample()));
    check(r.game == "toy" && r.version == "1.2.0" && r.mode == "circuit" && r.players == 4, "words and players");
    check(r.duration_seconds == 8 * 60 && r.ping_ms == 45 && r.ping95_ms == 90 && r.lost_percent == 1, "steps");
    check(r.ending == Ending::HostLeft && r.system == System::Linux, "ending and system");

    Record big = sample();
    big.players = 1000;
    big.duration_seconds = 1 << 30;
    big.ping_ms = big.ping95_ms = 1 << 30;
    big.lost_percent = 250;
    big.game = std::string(kMaxGame, 'g');
    big.version = std::string(kMaxVersion, 'V');
    big.mode = std::string(kMaxMode, 'm');
    const std::vector<uint8_t> largest = encode(big);
    check(largest.size() == kMaxPacket, "the largest packet has the size named for it");
    const Record high = decoded(largest);
    check(high.players == kMaxPlayers && high.duration_seconds == kMaxMinutes * 60 && high.ping_ms == kMaxPing &&
              high.ping95_ms == kMaxPing && high.lost_percent == 100,
          "upper limits");
    Record low = sample();
    low.players = low.duration_seconds = low.ping_ms = low.ping95_ms = low.lost_percent = -5;
    const Record floor = decoded(encode(low));
    check(floor.players == kMinPlayers && !floor.duration_seconds && !floor.ping_ms && !floor.lost_percent,
          "lower limits");

    for (const std::string& bad : {std::string(), std::string(kMaxVersion + 1, '1'), std::string("C:/Users/ada"),
                                   std::string("Ada Lovelace"), std::string("a\nb")}) {
        Record x = sample();
        x.version = bad;
        check(encode(x).empty(), "no packet for the version '" + bad + "'");
        x = sample();
        x.game = bad;
        check(encode(x).empty(), "no packet for the game '" + bad + "'");
        x = sample();
        x.mode = bad;
        check(encode(x).empty(), "no packet for the mode '" + bad + "'");
    }

    Record ping;
    std::vector<int> samples;
    for (int i = 1; i <= 100; ++i) samples.push_back(101 - i);
    set_ping(ping, samples);
    check(ping.ping_ms == 50 && ping.ping95_ms == 95, "average and 95 %");
    set_ping(ping, {7});
    check(ping.ping_ms == 7 && ping.ping95_ms == 7, "one sample");
    set_ping(ping, {});
    check(ping.ping_ms == 7, "no sample changes nothing");
}

RE_TEST(match_report_rejects_broken_and_oversized_packets) {
    const std::vector<uint8_t> good = encode(sample());
    check(decodes(good), "the sample");
    for (size_t n = 0; n < good.size(); ++n)
        check(!decodes(std::vector<uint8_t>(good.begin(), good.begin() + std::ptrdiff_t(n))),
              "cut to " + std::to_string(n));
    std::vector<uint8_t> x = good;
    x.push_back(0);
    check(!decodes(x), "one byte too many");
    x = good;
    x.resize(2000, 'a');
    check(!decodes(x), "oversized");
    const struct {
        size_t at;
        uint8_t value;
    } broken[] = {{0, 'X'}, {4, 2},   {5, 1},   {5, 65},   {6, 3},    {7, 3},  {9, 0xff},
                  {10, 46}, {11, 99}, {12, 91}, {14, 101}, {15, 200}, {15, 0}, {16, ' '}};
    for (const auto& b : broken) {
        x = good;
        x[b.at] = b.value;
        check(!decodes(x), "byte " + std::to_string(b.at) + " = " + std::to_string(b.value));
    }
}

RE_TEST(match_report_is_sent_only_with_consent_and_exactly_once) {
    re::lobby::UdpSocket server;
    check(server.open(kLoopback, 0, nullptr), "server socket");
    const uint16_t at = server.local_port();
    Sender sender;
    std::vector<std::string> log;
    const auto write = [&](const std::string& line) { log.push_back(line); };

    check(!sender.start(sample(), {}, kLoopback, at, 0, write), "a fresh install has no consent");
    check(!sender.start(sample(), {true, true}, kLoopback, at, 0, write), "a background or test run");
    check(!sender.start(sample(), {true, false}, 0, at, 0, write), "lobby = none: no address");
    check(!sender.start(sample(), {true, false}, kLoopback, 0, 0, write), "lobby = none: no port");
    Record bad = sample();
    bad.mode = "not a word";
    check(!sender.start(bad, {true, false}, kLoopback, at, 0, write), "a field that is not a word");
    sender.pump(10);
    check(sender.done() && log.empty() && drain(server).empty(), "nothing went out");

    check(sender.start(sample(), {true, false}, kLoopback, at, 0, write), "with consent");
    uint16_t from = 0;
    const std::vector<std::vector<uint8_t>> packets = drain(server, &from);
    check(packets.size() == 1 && packets[0] == encode(sample()), "one packet");
    check(log.size() == 1 && log[0].find(to_text(sample())) != std::string::npos, "the log holds the full record");
    server.send(kLoopback, from, answer());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    sender.pump(1);
    check(sender.done(), "answered");
    for (double now = 2; now < 20; now += 1) sender.pump(now);
    check(drain(server).empty(), "no second packet");

    // a second match of the same program
    check(sender.start(sample(), {true, false}, kLoopback, at, 30, write), "the next match");
    check(drain(server).size() == 1, "one packet again");
}

RE_TEST(match_report_is_dropped_when_the_server_is_silent) {
    re::lobby::UdpSocket server;
    check(server.open(kLoopback, 0, nullptr), "server socket");
    Sender sender;
    std::vector<std::string> log;
    check(sender.start(sample(), {true, false}, kLoopback, server.local_port(), 0,
                       [&](const std::string& line) { log.push_back(line); }),
          "started");
    for (double now = 0; now < 60; now += 0.5) sender.pump(now);
    check(sender.done(), "given up");
    check(drain(server).size() == size_t(Sender::kTries), "a few tries, then no more");
    check(log.size() == 2 && log[1].find("dropped") != std::string::npos, "the log says so");
}

RE_TEST(match_report_receiver_counts_checks_and_limits) {
    Registry reg;
    const std::vector<uint8_t> packet = encode(sample());
    const std::vector<toy::Toy::Datagram> out = reg.send(packet);
    check(out.size() == 1 && out[0].data == answer() && out[0].data.size() < packet.size(), "a short answer");
    check(reg.matches().series().size() == 1 && reg.matches().minutes.sum == 8 && reg.matches().ping.sum == 45, "sums");

    Record other = sample();
    other.game = "another";
    check(reg.send(encode(other)).empty(), "another game is not counted");
    std::vector<uint8_t> big = packet;
    big.resize(1500, 0);
    check(reg.send(big).empty(), "oversized: no answer");
    check(reg.matches().dropped_invalid == 2 && reg.matches().minutes.count == 1, "both rejected");

    int answered = 0;
    for (int i = 0; i < 1000; ++i) answered += int(reg.send(packet, 1.0, 0x0a000002u).size());
    check(answered == 6 && reg.matches().dropped_rate == 994, "a flood from one address: " + std::to_string(answered));
    check(reg.send(packet, 1.0, 0x0a000003u).size() == 1, "other addresses are not held up");
    check(reg.send(packet, 200.0, 0x0a000002u).size() == 1, "later the address may report again");

    Registry off("");
    check(off.send(packet).empty() && off.matches().series().empty() && off.stats().malformed == 1,
          "without a game id a report is a foreign packet");
}

RE_TEST(match_report_metrics_stay_bounded_whatever_strangers_send) {
    Registry reg;
    for (int i = 0; i < 3000; ++i) {
        Record r = sample();
        r.version = "v" + std::to_string(i);
        r.mode = "m" + std::to_string(i / 2);
        r.players = 2 + i % 60;
        r.system = System(i % 3);
        r.ending = Ending(i % 3);
        reg.send(encode(r), 0, uint32_t(0x0b000000u + i));
    }
    check(reg.matches().minutes.count == 3000, "all counted");
    check(reg.matches().series().size() <= kMaxSeries + 3 * 8,
          "series: " + std::to_string(reg.matches().series().size()));
    const re::lobby::ServerSpec spec{"toy-lobby", "toy", "TOY_LOBBY", 1, 0, "1", "toy"};
    check(re::lobby::parse_options(spec, {}).cfg.report_game == "toy", "the spec turns the receiver on");
    re::lobby::HttpRuntime rt;
    const std::string body = re::lobby::route<toy::Toy>(spec, reg, rt, {"GET", "/metrics"}, 1).body;
    check(body.size() <= re::lobby::kHttpMaxMetrics, "bytes: " + std::to_string(body.size()));
    for (const char* name :
         {"gm_match_total{mode=\"m0\",version=\"v0\",players=\"2\",system=\"windows\",ended=", "version=\"other\"",
          "players=\"9+\"", "gm_match_minutes_sum{", "gm_match_ping_ms_sum{", "gm_match_ping95_ms_sum{",
          "gm_match_lost_percent_sum{", "gm_match_duration_minutes_count 3000",
          "gm_match_worst_ping_ms_bucket{le=\"100\"} 3000", "gm_match_loss_percent_bucket{le=\"0\"} 0",
          "gm_match_dropped_total{why=\"invalid\"} 0", "gm_lobby_sessions 0"})
        check(body.find(name) != std::string::npos, name);
    check(body.find("10.") == std::string::npos, "no address");
}

RE_TEST(match_report_in_the_launcher_is_off_and_shows_the_real_record) {
    Silent view;
    lantern::Lantern launcher(lantern::info(), view);
    launcher.start(".", {"-background"});
    const re::launcher::Control* tick = launcher.model.find("match_report");
    const re::launcher::Control* shown = launcher.model.find("match_report_example");
    const re::launcher::Control* page = launcher.model.find("match_report_page");
    check(tick && shown && page, "the three controls");
    if (!tick || !shown || !page) return;
    check(tick->value == "0" && !tick->checked(), "off in a fresh install");
    check(shown->value == example_text("lantern", "1.0", "race"), "the example");
    // the example is what the encoder makes of these values, nothing is written by hand
    for (const char* line : {"game: lantern", "duration: 7 min", "average ping: 45 ms", "worst ping (95 %): 90 ms",
                             "lost packets: 1 %", "ended: finished", "report format: 1"})
        check(shown->value.find(line) != std::string::npos, line);
    check(page->url.rfind("https://", 0) == 0, "the link");
    std::string on;
    for (const std::string& a : launcher.model.arguments()) on += a + " ";
    check(on.find("-matchreport") == std::string::npos, "off passes nothing");
    check(launcher.model.validate(false).empty(), "a text of several lines is no problem");
    launcher.model.reset();
    check(shown->value == example_text("lantern", "1.0", "race"), "Defaults keep the example");
    launcher.model.set("match_report", "1");
    on.clear();
    for (const std::string& a : launcher.model.arguments()) on += a + " ";
    check(on.find("-matchreport") != std::string::npos, "ticked passes the switch");
}
