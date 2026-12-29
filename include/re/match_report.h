// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The anonymous match report: one small record after a network game, sent by the host and only with the consent of the
// player, to find problems (broken connections, high ping, a version that fails). This header is the one place that
// says what a record holds, how it looks on the wire and how it reads: the game (re/match_sender.h), the lobby server
// (re/match_stats.h) and the example in the launcher use the same code. Header only, no socket. See
// docs/match-report.md.
//
// Never in a record: names, IP addresses, profile, device or install identifier, chat, time of day, file paths,
// results of single players. A new field needs a problem it helps to find.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace re::match {

constexpr uint8_t kFormat = 1;
// Limits of a field. Larger values are cut to the limit.
constexpr int kMaxMinutes = 1440, kMaxPing = 2000, kMinPlayers = 2, kMaxPlayers = 64;
constexpr size_t kMaxGame = 16, kMaxVersion = 24, kMaxMode = 16;

enum class Ending : uint8_t { Finished, HostLeft, ConnectionLost };
enum class System : uint8_t { Windows, MacOS, Linux };

inline System this_system() {
#if defined(_WIN32)
    return System::Windows;
#elif defined(__APPLE__)
    return System::MacOS;
#else
    return System::Linux;
#endif
}

inline const char* name(Ending e) {
    return e == Ending::Finished ? "finished" : e == Ending::HostLeft ? "host left" : "connection lost";
}
inline const char* name(System s) {
    return s == System::Windows ? "Windows" : s == System::MacOS ? "macOS" : "Linux";
}

// What the game measured. Encoding rounds: the duration to the minute, ping to 5 ms.
struct Record {
    std::string game;     // short id of the game, a-z 0-9 - ("nfsu")
    std::string version;  // version of the game, letters, digits, . - _ +
    std::string mode;     // one of the fixed modes of the game, a-z 0-9 - _ ("circuit")
    int players = 0;      // at the start of the game
    int duration_seconds = 0;
    int ping_ms = 0;    // average
    int ping95_ms = 0;  // 95 % of the samples are not worse
    int lost_percent = 0;
    Ending ending = Ending::Finished;
    System system = this_system();
};

// The record as it is sent: every number in its step and inside its limits.
inline Record rounded(Record r) {
    const auto clamp = [](int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; };
    r.players = clamp(r.players, kMinPlayers, kMaxPlayers);
    r.duration_seconds = (clamp(r.duration_seconds, 0, kMaxMinutes * 60) + 30) / 60 * 60;
    r.ping_ms = (clamp(r.ping_ms, 0, kMaxPing) + 2) / 5 * 5;
    r.ping95_ms = (clamp(r.ping95_ms, 0, kMaxPing) + 2) / 5 * 5;
    r.lost_percent = clamp(r.lost_percent, 0, 100);
    return r;
}

// Average and 95 % value of the round trips the game measured during the match. No sample: both stay 0.
inline void set_ping(Record& r, std::vector<int> samples_ms) {
    if (samples_ms.empty()) return;
    std::sort(samples_ms.begin(), samples_ms.end());
    int64_t sum = 0;
    for (const int v : samples_ms) sum += v;
    r.ping_ms = int(sum / int64_t(samples_ms.size()));
    r.ping95_ms = samples_ms[(samples_ms.size() * 95 + 99) / 100 - 1];
}

namespace detail {
inline bool word(const std::string& s, size_t max, const char* extra) {
    if (s.empty() || s.size() > max) return false;
    const std::string more = extra;
    for (const char c : s)
        if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && more.find(c) == std::string::npos) return false;
    return true;
}
inline bool words_fit(const Record& r) {
    return word(r.game, kMaxGame, "-") && word(r.version, kMaxVersion, "ABCDEFGHIJKLMNOPQRSTUVWXYZ.-_+") &&
           word(r.mode, kMaxMode, "-_");
}
}  // namespace detail

// ---- the wire ---------------------------------------------------------------------------------------------------
// "REMR", format, players, ending, system, minutes (2), ping (2), ping95 (2), lost, then game, version and mode, each
// with its length in front. Numbers little endian. The answer is "REMA" and the format, shorter than any report.

constexpr size_t kFixedSize = 15;
constexpr size_t kMaxPacket = kFixedSize + 3 + kMaxGame + kMaxVersion + kMaxMode;

// Empty: game, version or mode is not a word as above, nothing may be sent.
inline std::vector<uint8_t> encode(const Record& measured) {
    if (!detail::words_fit(measured)) return {};
    const Record r = rounded(measured);
    std::vector<uint8_t> out = {'R', 'E', 'M', 'R', kFormat, uint8_t(r.players), uint8_t(r.ending), uint8_t(r.system)};
    for (const int v : {r.duration_seconds / 60, r.ping_ms, r.ping95_ms}) {
        out.push_back(uint8_t(v & 0xff));
        out.push_back(uint8_t(v >> 8));
    }
    out.push_back(uint8_t(r.lost_percent));
    for (const std::string* s : {&r.game, &r.version, &r.mode}) {
        out.push_back(uint8_t(s->size()));
        out.insert(out.end(), s->begin(), s->end());
    }
    return out;
}

inline bool is_report(const uint8_t* d, size_t n) {
    return n >= 4 && d[0] == 'R' && d[1] == 'E' && d[2] == 'M' && d[3] == 'R';
}

// Strict: exactly what encode writes, every number in its step and limits.
inline bool decode(const uint8_t* d, size_t n, Record* out) {
    if (!is_report(d, n) || n < kFixedSize + 6 || n > kMaxPacket || d[4] != kFormat || d[6] > 2 || d[7] > 2)
        return false;
    Record r;
    r.players = d[5];
    r.ending = Ending(d[6]);
    r.system = System(d[7]);
    r.duration_seconds = (d[8] | d[9] << 8) * 60;
    r.ping_ms = d[10] | d[11] << 8;
    r.ping95_ms = d[12] | d[13] << 8;
    r.lost_percent = d[14];
    const Record same = rounded(r);
    if (same.players != r.players || same.duration_seconds != r.duration_seconds || same.ping_ms != r.ping_ms ||
        same.ping95_ms != r.ping95_ms || same.lost_percent != r.lost_percent)
        return false;
    size_t at = kFixedSize;
    for (std::string* s : {&r.game, &r.version, &r.mode}) {
        if (at >= n || at + 1 + d[at] > n) return false;
        s->assign(reinterpret_cast<const char*>(d) + at + 1, d[at]);
        at += 1 + size_t(d[at]);
    }
    if (at != n || !detail::words_fit(r)) return false;
    *out = r;
    return true;
}

inline std::vector<uint8_t> answer() {
    return {'R', 'E', 'M', 'A', kFormat};
}

// ---- readable ---------------------------------------------------------------------------------------------------

// Every field of the record, one line each: the log of the game and the example in the launcher.
inline std::string to_text(const Record& measured) {
    const Record r = rounded(measured);
    return "game: " + r.game + "\ngame version: " + r.version + "\nmode: " + r.mode +
           "\nplayers: " + std::to_string(r.players) + "\nduration: " + std::to_string(r.duration_seconds / 60) +
           " min" + "\naverage ping: " + std::to_string(r.ping_ms) + " ms" +
           "\nworst ping (95 %): " + std::to_string(r.ping95_ms) + " ms" +
           "\nlost packets: " + std::to_string(r.lost_percent) + " %" + "\nended: " + name(r.ending) +
           "\nsystem: " + name(r.system) + "\nreport format: " + std::to_string(kFormat);
}

// The example of the launcher: a made-up game on this system, through the real packet and back.
inline std::string example_text(const std::string& game, const std::string& version, const std::string& mode,
                                System system = this_system()) {
    Record r;
    r.system = system;
    r.game = game;
    r.version = version;
    r.mode = mode;
    r.players = 4;
    r.duration_seconds = 7 * 60 + 12;
    r.ping_ms = 43;
    r.ping95_ms = 88;
    r.lost_percent = 1;
    const std::vector<uint8_t> packet = encode(r);
    Record sent;
    return decode(packet.data(), packet.size(), &sent) ? to_text(sent) : std::string();
}

}  // namespace re::match
