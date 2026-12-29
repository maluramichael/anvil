// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// What the lobby server keeps of the match reports (re/match_report.h): sums and counts, never a single record and
// never an address. Anyone can send a report, so the numbers can be faked and the number of label values is limited.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>

#include "re/match_report.h"

namespace re::match {

constexpr size_t kMaxModes = 16, kMaxVersions = 32, kMaxSeries = 100;

// Cumulative buckets as Prometheus wants them.
struct Histogram {
    std::array<int, 6> limits;
    std::array<uint64_t, 6> below{};
    uint64_t count = 0, sum = 0;
    void add(int v) {
        for (size_t i = 0; i < limits.size(); ++i)
            if (v <= limits[i]) ++below[i];
        ++count;
        sum += uint64_t(v);
    }
};

class Totals {
public:
    struct Key {
        std::string mode, version;
        int players;  // 9 stands for more than 8
        System system;
        bool operator<(const Key& o) const {
            return std::tie(mode, version, players, system) < std::tie(o.mode, o.version, o.players, o.system);
        }
    };
    struct Series {
        std::array<uint64_t, 3> ended{};  // by Ending
        uint64_t minutes = 0, ping = 0, ping95 = 0, lost = 0;
    };

    uint64_t dropped_rate = 0, dropped_invalid = 0;
    Histogram minutes{{1, 3, 5, 10, 20, 60}}, ping{{25, 50, 100, 150, 250, 500}}, ping95{{25, 50, 100, 150, 250, 500}},
        lost{{0, 1, 2, 5, 10, 25}};

    // r as decode() gave it.
    void add(const Record& r) {
        Key key{limited(modes_, r.mode, kMaxModes), limited(versions_, r.version, kMaxVersions),
                r.players > 8 ? 9 : r.players, r.system};
        if (series_.size() >= kMaxSeries && !series_.count(key)) key.mode = key.version = "other";
        Series& s = series_[key];
        const int m = r.duration_seconds / 60;
        ++s.ended[size_t(r.ending)];
        s.minutes += uint64_t(m);
        s.ping += uint64_t(r.ping_ms);
        s.ping95 += uint64_t(r.ping95_ms);
        s.lost += uint64_t(r.lost_percent);
        minutes.add(m);
        ping.add(r.ping_ms);
        ping95.add(r.ping95_ms);
        lost.add(r.lost_percent);
    }

    const std::map<Key, Series>& series() const { return series_; }

private:
    static std::string limited(std::set<std::string>& seen, const std::string& v, size_t max) {
        if (seen.count(v)) return v;
        if (seen.size() >= max) return "other";
        seen.insert(v);
        return v;
    }
    std::map<Key, Series> series_;
    std::set<std::string> modes_, versions_;
};

}  // namespace re::match
