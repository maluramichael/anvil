# Anonymous match report

A tiny record that the host of a network game sends once, after the game, to the lobby server. **We do this only to
find problems**: connections that break off, high ping, a version or a system that fails. No advertising, no profiles
of players, not passed on. **Off unless the player ticks it in the launcher.**

## The record

| Field | Example | The problem it helps to find |
|---|---|---|
| game | `lantern` | which game |
| game version | `1.0` | a version that fails |
| mode | `race` | a problem in one mode only |
| players | `4` | trouble that starts with more players |
| duration, to the minute | `7 min` | games that break off early |
| average ping, steps of 5 ms | `45 ms` | slow connections |
| worst ping (95 %), steps of 5 ms | `90 ms` | stutter that an average hides |
| lost packets, percent | `1 %` | lossy connections |
| ended | `finished`, `host left`, `connection lost` | how games fail |
| system | `Windows`, `macOS`, `Linux` | a system that fails |
| report format | `1` | to read the packet |

Never in it: names, IP addresses, profile, device or install identifier, chat, time of day, file paths, results of
single players. The words (game, version, mode) allow only a few characters, so no free text fits. A new field needs
a problem it helps to find.

## Who sends and who receives

- **Only the host**, once after the game, over UDP to the lobby server of the game.
- Nothing goes out without consent, with `lobby = none`, in background and test runs. Without an answer the sender
  tries three times, two seconds apart, then drops the record. Nothing is stored for later, and nothing waits: a game
  that exits right away just exits. An answer that gets lost can count one game twice.
- The full readable record goes to the log of the game, so that anybody can check it.
- The server sees the sender's address, as with every packet. It keeps it in memory for a few minutes to limit floods,
  never writes it, never logs it and never links it with the record.
- Single records are not stored. The server only counts them (below). Anyone can send a packet, so **the numbers can
  be faked**.

## In a game

Launcher (`declare()`), next to the other network settings:

```cpp
add_match_report("online", "nfsu", version, "circuit", "https://games.devnetik.de/match-report")
    .stored("game", "network", "match_report")
    .as_flag({"-matchreport"});
```

That adds the tick box (off), the reason, a complete example made by the real encoder and a button to the public page.

Engine, on the host, when a network game ends (link `anvil::lobby`):

```cpp
re::match::Record r;
r.game = "nfsu";
r.version = version;
r.mode = "circuit";  // one of a fixed list of the game
r.players = players;
r.duration_seconds = seconds;
re::match::set_ping(r, round_trips_ms);
r.lost_percent = lost_percent;
r.ending = re::match::Ending::HostLeft;
sender.start(r, {settings.match_report, background_mode()}, lobby_ip, lobby_port, now, log);
// every frame: sender.pump(now);
```

Lobby server: name the game in `ServerSpec::report_game` (the seventh value). Without it reports are foreign packets.
Old lobby packets stay as they are.

```cpp
constexpr re::lobby::ServerSpec kSpec{"nfsu-lobby", "...", "NFSU_LOBBY", 26191, 300, VERSION, "nfsu"};
```

## Metrics

`GET /metrics` of the lobby server, on the internal HTTP port. All counters start at zero with the server.

| Metric | Labels |
|---|---|
| `gm_match_total` | `mode`, `version`, `players` (2 to 8, `9+`), `system`, `ended` (`finished`, `host_left`, `connection_lost`) |
| `gm_match_minutes_sum`, `gm_match_ping_ms_sum`, `gm_match_ping95_ms_sum`, `gm_match_lost_percent_sum` | `mode`, `version`, `players`, `system` |
| histograms `gm_match_duration_minutes`, `gm_match_ping_ms`, `gm_match_worst_ping_ms`, `gm_match_loss_percent` | none |
| `gm_match_dropped_total` | `why` (`rate`, `invalid`) |

Divide a `_sum` by the matching `sum by (...) (gm_match_total)` for an average. The number of all games is
`gm_match_duration_minutes_count`, which exists from the start, unlike a labelled series.

Limits against strangers: 16 modes, 32 versions and 100 label combinations, the rest counts as `other`; six reports at
once per address, then one a minute.
