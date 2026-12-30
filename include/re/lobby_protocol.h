// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The packets between a host, a player and the lobby server. The server only shows who hosts and passes on the public
// address for a join, the traffic of a game never goes through it. Client and server of a game share one ProtocolSpec,
// the registry and the server frame are re/lobby.h and re/lobby_server.h.
//
// One UDP datagram, at most kMaxDatagram bytes, little-endian (re/wire.h). Header of kLobbyHeaderSize bytes: the four
// bytes of ProtocolSpec::magic, u16 version, u8 type, u8 0, u32 request number (the answer carries it back).
//
// Released programs speak these packets: no byte of them may change. Fields that came later stand behind everything an
// older program knows, and a reader takes a missing one as "not set". Header only, so a lobby server that is built with
// a Makefile needs no further source file.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "re/wire.h"

namespace re::lobby {

// What differs between the games, one constant object per game.
struct ProtocolSpec {
    char magic[4];  // the first four bytes of every packet
    uint16_t version;
    uint16_t default_port;
    const char* game;  // for texts
    // The fields that came later exist: SessionInfo::running and version, RegisteredMsg::hides_running,
    // ListingEntry::version. false: they are neither written nor read.
    bool session_state;
};

constexpr size_t kMaxDatagram = 1200;
constexpr size_t kLobbyHeaderSize = 12;
constexpr size_t kMaxSessionNameBytes = 32;
constexpr size_t kMaxVersionBytes = 16;  // the version of a game as text, "dev-1234567+"
// A List request is at least this large, so the answer (up to kListPageSize entries) is only a few times larger: a
// forged sender address gains little.
constexpr size_t kListRequestBytes = 128;
constexpr size_t kListPageSize = 8;

enum class LobbyMsg : uint8_t {
    Register = 1,    // host -> server: announce or refresh a session (sign of life)
    Registered = 2,  // server -> host: id, interval, address as the server sees it
    Unregister = 3,  // host -> server: the session has ended
    List = 4,        // player -> server: the list, page n
    Listing = 5,     // server -> player: one page of the list
    Join = 6,        // player -> server: wants to join session n
    JoinInfo = 7,    // server -> player: address of the host
    Introduce = 8,   // server -> host: address of the player, a packet to it opens the NAT of the host
    Refused = 9,     // server -> sender: refused, with the reason
};

enum class LobbyRefuse : uint8_t { Full = 1, PerAddress = 2, Version = 3, BadRequest = 4 };

struct LobbyHeader {
    LobbyMsg type = LobbyMsg::List;  // as received, it can be a value without a name
    uint32_t nonce = 0;
};

// What the host tells about its session. The texts are as received: filter them with re::net::clean_name before use.
struct SessionInfo {
    uint64_t key = 0;  // random for each session, only host and server know it
    uint8_t players = 1;
    uint8_t max_players = 2;
    uint8_t mode = 0;  // a number of the game
    uint32_t game_version = 0;
    std::string name;
    bool running = false;   // the game has begun
    std::string version{};  // as text, empty: the host sends none; NOLINT(readability-redundant-member-init)
};

struct RegisteredMsg {
    uint32_t id = 0;
    uint16_t refresh_seconds = 10;
    uint32_t seen_ip = 0;  // the host as the server sees it, behind a NAT the public address
    uint16_t seen_port = 0;
    bool hides_running = false;  // the server keeps running games from players, an older one lists them as open
};

struct ListingEntry {
    uint32_t id = 0;
    uint32_t ip = 0;
    uint16_t port = 0;
    uint8_t players = 0;
    uint8_t max_players = 0;
    uint8_t mode = 0;
    uint32_t game_version = 0;
    uint16_t age_seconds = 0;
    std::string name;
    std::string version{};  // NOLINT(readability-redundant-member-init)
};

struct ListingMsg {
    uint16_t page = 0;
    uint16_t pages = 1;
    uint16_t total = 0;
    std::vector<ListingEntry> entries;
};

// The address in JoinInfo and Introduce. ip 0: the session is unknown.
struct AddressMsg {
    uint32_t id = 0;
    uint32_t ip = 0;
    uint16_t port = 0;
};

inline const char* lobby_msg_name(LobbyMsg type) {
    switch (type) {
        case LobbyMsg::Register:
            return "Register";
        case LobbyMsg::Registered:
            return "Registered";
        case LobbyMsg::Unregister:
            return "Unregister";
        case LobbyMsg::List:
            return "List";
        case LobbyMsg::Listing:
            return "Listing";
        case LobbyMsg::Join:
            return "Join";
        case LobbyMsg::JoinInfo:
            return "JoinInfo";
        case LobbyMsg::Introduce:
            return "Introduce";
        case LobbyMsg::Refused:
            return "Refused";
    }
    return "?";
}

inline const char* lobby_refuse_text(LobbyRefuse reason) {
    switch (reason) {
        case LobbyRefuse::Full:
            return "the lobby is full";
        case LobbyRefuse::PerAddress:
            return "too many sessions from this address";
        case LobbyRefuse::Version:
            return "another protocol version";
        case LobbyRefuse::BadRequest:
            return "request refused";
    }
    return "?";
}

// Only the size and the magic, the version may be another one.
inline bool is_lobby_packet(const ProtocolSpec& spec, const uint8_t* data, size_t size) {
    return size >= kLobbyHeaderSize && std::memcmp(data, spec.magic, sizeof(spec.magic)) == 0;
}

// false for a wrong magic, a wrong version or a packet that is too short. *version is set as soon as the magic is
// right, so that a server can refuse another version.
inline bool read_lobby_header(const ProtocolSpec& spec, net::WireReader& reader, LobbyHeader* header,
                              uint16_t* version = nullptr) {
    for (const char c : spec.magic)
        if (reader.u8() != uint8_t(c)) return false;
    const uint16_t found = reader.u16();
    header->type = LobbyMsg(reader.u8());
    reader.u8();
    header->nonce = reader.u32();
    if (version) *version = found;
    return reader.ok() && found == spec.version;
}

namespace detail {

inline net::WireWriter start_packet(const ProtocolSpec& spec, LobbyMsg type, uint32_t nonce) {
    net::WireWriter w;
    for (const char c : spec.magic) w.u8(uint8_t(c));
    w.u16(spec.version);
    w.u8(uint8_t(type));
    w.u8(0);
    w.u32(nonce);
    return w;
}

// Whether a field that came later follows.
inline bool has_more(const ProtocolSpec& spec, const net::WireReader& reader) {
    return spec.session_state && reader.ok() && reader.remaining() > 0;
}

}  // namespace detail

// The decode functions read what follows the header and return false for a packet that is cut.

inline std::vector<uint8_t> encode_register(const ProtocolSpec& spec, uint32_t nonce, const SessionInfo& info) {
    net::WireWriter w = detail::start_packet(spec, LobbyMsg::Register, nonce);
    w.u64(info.key);
    w.u8(info.players);
    w.u8(info.max_players);
    w.u8(info.mode);
    w.u32(info.game_version);
    w.text(info.name);
    // A waiting session without a version text stays the packet of an older host.
    if (spec.session_state && (info.running || !info.version.empty())) {
        w.u8(info.running ? 1 : 0);
        if (!info.version.empty()) w.text(info.version);
    }
    return w.take();
}

inline bool decode_register(const ProtocolSpec& spec, net::WireReader& reader, SessionInfo* info) {
    info->key = reader.u64();
    info->players = reader.u8();
    info->max_players = reader.u8();
    info->mode = reader.u8();
    info->game_version = reader.u32();
    info->name = reader.text();
    info->running = detail::has_more(spec, reader) && reader.u8() != 0;
    info->version = detail::has_more(spec, reader) ? reader.text() : std::string();
    return reader.ok();
}

inline std::vector<uint8_t> encode_registered(const ProtocolSpec& spec, uint32_t nonce, const RegisteredMsg& msg) {
    net::WireWriter w = detail::start_packet(spec, LobbyMsg::Registered, nonce);
    w.u32(msg.id);
    w.u16(msg.refresh_seconds);
    w.u32(msg.seen_ip);
    w.u16(msg.seen_port);
    if (spec.session_state && msg.hides_running) w.u8(1);
    return w.take();
}

inline bool decode_registered(const ProtocolSpec& spec, net::WireReader& reader, RegisteredMsg* msg) {
    msg->id = reader.u32();
    msg->refresh_seconds = reader.u16();
    msg->seen_ip = reader.u32();
    msg->seen_port = reader.u16();
    msg->hides_running = detail::has_more(spec, reader) && reader.u8() != 0;
    return reader.ok();
}

inline std::vector<uint8_t> encode_unregister(const ProtocolSpec& spec, uint32_t nonce, uint64_t key) {
    net::WireWriter w = detail::start_packet(spec, LobbyMsg::Unregister, nonce);
    w.u64(key);
    return w.take();
}

inline std::vector<uint8_t> encode_list(const ProtocolSpec& spec, uint32_t nonce, uint16_t page) {
    net::WireWriter w = detail::start_packet(spec, LobbyMsg::List, nonce);
    w.u16(page);
    w.pad_to(kListRequestBytes);
    return w.take();
}

// At most kListPageSize entries, so that the packet stays below kMaxDatagram.
inline std::vector<uint8_t> encode_listing(const ProtocolSpec& spec, uint32_t nonce, const ListingMsg& msg) {
    net::WireWriter w = detail::start_packet(spec, LobbyMsg::Listing, nonce);
    w.u16(msg.page);
    w.u16(msg.pages);
    w.u16(msg.total);
    w.u8(uint8_t(msg.entries.size()));
    for (const ListingEntry& e : msg.entries) {
        w.u32(e.id);
        w.u32(e.ip);
        w.u16(e.port);
        w.u8(e.players);
        w.u8(e.max_players);
        w.u8(e.mode);
        w.u32(e.game_version);
        w.u16(e.age_seconds);
        w.text(e.name);
    }
    // One text per entry, behind all entries.
    const auto has_version = [](const ListingEntry& e) { return !e.version.empty(); };
    if (spec.session_state && std::any_of(msg.entries.begin(), msg.entries.end(), has_version))
        for (const ListingEntry& e : msg.entries) w.text(e.version);
    return w.take();
}

inline bool decode_listing(const ProtocolSpec& spec, net::WireReader& reader, ListingMsg* msg) {
    msg->page = reader.u16();
    msg->pages = reader.u16();
    msg->total = reader.u16();
    const size_t count = reader.u8();
    msg->entries.clear();
    for (size_t i = 0; i < count && reader.ok(); ++i) {
        ListingEntry e;
        e.id = reader.u32();
        e.ip = reader.u32();
        e.port = reader.u16();
        e.players = reader.u8();
        e.max_players = reader.u8();
        e.mode = reader.u8();
        e.game_version = reader.u32();
        e.age_seconds = reader.u16();
        e.name = reader.text();
        msg->entries.push_back(std::move(e));
    }
    if (detail::has_more(spec, reader))
        for (ListingEntry& e : msg->entries) e.version = reader.text();
    return reader.ok();
}

inline std::vector<uint8_t> encode_join(const ProtocolSpec& spec, uint32_t nonce, uint32_t id) {
    net::WireWriter w = detail::start_packet(spec, LobbyMsg::Join, nonce);
    w.u32(id);
    return w.take();
}

// type: JoinInfo or Introduce.
inline std::vector<uint8_t> encode_address_msg(const ProtocolSpec& spec, LobbyMsg type, uint32_t nonce,
                                               const AddressMsg& msg) {
    net::WireWriter w = detail::start_packet(spec, type, nonce);
    w.u32(msg.id);
    w.u32(msg.ip);
    w.u16(msg.port);
    return w.take();
}

inline bool decode_address_msg(net::WireReader& reader, AddressMsg* msg) {
    msg->id = reader.u32();
    msg->ip = reader.u32();
    msg->port = reader.u16();
    return reader.ok();
}

inline std::vector<uint8_t> encode_refused(const ProtocolSpec& spec, uint32_t nonce, LobbyRefuse reason) {
    net::WireWriter w = detail::start_packet(spec, LobbyMsg::Refused, nonce);
    w.u8(uint8_t(reason));
    return w.take();
}

}  // namespace re::lobby
