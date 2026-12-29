// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Sends the match report (re/match_report.h) from the game of the host to the lobby server, once after the game,
// without ever waiting. Needs anvil::lobby (the UDP socket).
//
//   sender.start(record, {settings.match_report, background_mode()}, lobby_ip, lobby_port, now, log);
//   sender.pump(now);  // every frame; a game that ends before the answer just drops it
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "re/lobby_server.h"
#include "re/match_report.h"

namespace re::match {

struct When {
    bool consent = false;     // the player ticked it in the launcher
    bool unattended = false;  // background or test run
};

class Sender {
public:
    using Log = std::function<void(const std::string&)>;
    static constexpr int kTries = 3;
    static constexpr double kEvery = 2.0;  // seconds between the tries

    // false: nothing is sent (no consent, unattended, no lobby server, or a field that is not a word).
    bool start(const Record& r, When when, uint32_t ip, uint16_t port, double now, Log log = {}) {
        tries_ = 0;
        packet_.clear();
        if (!when.consent || when.unattended || !ip || !port) return false;
        packet_ = encode(r);
        if (packet_.empty() || (!socket_.local_port() && !socket_.open(0, 0, nullptr))) {
            packet_.clear();
            return false;
        }
        ip_ = ip;
        port_ = port;
        log_ = std::move(log);
        if (log_) log_("Match report to the lobby server:\n" + to_text(r));
        send(now);
        return true;
    }

    // Reads the answer and tries again while there is none. After kTries it is dropped for good.
    void pump(double now) {
        if (done()) return;
        uint32_t ip = 0;
        uint16_t port = 0;
        std::vector<uint8_t> in;
        if (socket_.receive(&ip, &port, &in, 0) && ip == ip_ && port == port_ && in == answer()) {
            packet_.clear();
        } else if (now - sent_at_ >= kEvery) {
            if (tries_ < kTries) return send(now);
            packet_.clear();
            if (log_) log_("Match report dropped: the lobby server did not answer.");
        }
    }

    bool done() const { return packet_.empty(); }

private:
    void send(double now) {
        ++tries_;
        sent_at_ = now;
        socket_.send(ip_, port_, packet_);
    }

    re::lobby::UdpSocket socket_;
    std::vector<uint8_t> packet_;
    Log log_;
    uint32_t ip_ = 0;
    uint16_t port_ = 0;
    int tries_ = 0;
    double sent_at_ = 0;
};

}  // namespace re::match
