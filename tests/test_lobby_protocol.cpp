// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The lobby packets against the bytes of released programs. The golden bytes were recorded from the encoders of two
// games before their code moved here: without session_state the bytes of the one, with it those of the other. Only the
// magic is the one of the test. If a check of golden bytes fails, the change breaks programs people have installed.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "re/lobby_protocol.h"
#include "re/test.h"

using re::net::WireReader;
using re::test::check;
using namespace re::lobby;

namespace {

using Bytes = std::vector<uint8_t>;

constexpr ProtocolSpec kPlain{{'T', 'S', 'T', 'A'}, 1, 26001, "A", false};
constexpr ProtocolSpec kState{{'T', 'S', 'T', 'B'}, 1, 26002, "B", true};

constexpr uint32_t kNonce = 0xA1B2C3D4;
constexpr uint64_t kKey = 0x1122334455667788;
constexpr uint32_t kHostIp = 0xCB007107;    // 203.0.113.7
constexpr uint32_t kPlayerIp = 0xC6336409;  // 198.51.100.9

// The golden bytes start behind the magic: u16 version, u8 type, u8 0, u32 nonce, then the body.

// u64 key | u8 players | u8 maximum | u8 mode | u32 game version | u8 length, name
const Bytes kRegister = {0x01, 0x00, 0x01, 0x00, 0xd4, 0xc3, 0xb2, 0xa1,                    //
                         0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x03, 0x04, 0x01,  //
                         0x04, 0x03, 0x02, 0x01, 0x06, 'G',  'o',  'l',  'd',  'e',  'n'};
// u32 id | u16 refresh seconds | u32 seen ip | u16 seen port
const Bytes kRegistered = {0x01, 0x00, 0x02, 0x00, 0xd4, 0xc3, 0xb2, 0xa1, 0x0d, 0x0c,
                           0x0b, 0x0a, 0x34, 0x12, 0x07, 0x71, 0x00, 0xcb, 0x77, 0x66};
// u64 key
const Bytes kUnregister = {0x01, 0x00, 0x03, 0x00, 0xd4, 0xc3, 0xb2, 0xa1,
                           0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
// u16 page, then zeros up to 128 bytes
const Bytes kListStart = {0x01, 0x00, 0x04, 0x00, 0xd4, 0xc3, 0xb2, 0xa1, 0x02, 0x01};
// u16 page | u16 pages | u16 total | u8 count, then for each entry: u32 id | u32 ip | u16 port | u8 players |
// u8 maximum | u8 mode | u32 game version | u16 age in seconds | u8 length, name
const Bytes kListing = {0x01, 0x00, 0x05, 0x00, 0xd4, 0xc3, 0xb2, 0xa1,                                //
                        0x02, 0x01, 0x04, 0x03, 0x06, 0x05, 0x02,                                      //
                        0x0d, 0x0c, 0x0b, 0x0a, 0x07, 0x71, 0x00, 0xcb, 0x77, 0x66, 0x02, 0x06, 0x01,  //
                        0x04, 0x03, 0x02, 0x01, 0xe8, 0xfd, 0x06, 'G',  'o',  'l',  'd',  'e',  'n',   //
                        0x11, 0x10, 0x0f, 0x0e, 0x09, 0x64, 0x33, 0xc6, 0x34, 0x12, 0x01, 0x04, 0x02,  //
                        0x08, 0x07, 0x06, 0x05, 0x41, 0x00, 0x04, 'Z',  'w',  'e',  'i'};
// u32 id
const Bytes kJoin = {0x01, 0x00, 0x06, 0x00, 0xd4, 0xc3, 0xb2, 0xa1, 0x0d, 0x0c, 0x0b, 0x0a};
// u32 id | u32 ip | u16 port
const Bytes kJoinInfo = {0x01, 0x00, 0x07, 0x00, 0xd4, 0xc3, 0xb2, 0xa1, 0x0d,
                         0x0c, 0x0b, 0x0a, 0x07, 0x71, 0x00, 0xcb, 0x77, 0x66};
const Bytes kIntroduce = {0x01, 0x00, 0x08, 0x00, 0xd4, 0xc3, 0xb2, 0xa1, 0x11,
                          0x10, 0x0f, 0x0e, 0x09, 0x64, 0x33, 0xc6, 0x34, 0x12};
// u8 reason
const Bytes kRefused = {0x01, 0x00, 0x09, 0x00, 0xd4, 0xc3, 0xb2, 0xa1, 0x02};

// What only session_state adds, behind the packet above.
const Bytes kRunning = {0x01};                                            // Register: u8 running
const Bytes kRunningVersion = {0x01, 0x05, '0', '.', '7', '.', '0'};      // Register: u8 running | u8 length, version
const Bytes kWaitingVersion = {0x00, 0x05, '0', '.', '7', '.', '0'};      // the same, waiting
const Bytes kHidesRunning = {0x01};                                       // Registered: u8
const Bytes kSecondEntryVersion = {0x00, 0x05, '0', '.', '7', '.', '0'};  // Listing: u8 length, version per entry

Bytes operator+(Bytes a, const Bytes& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// The packet as a program with this spec sends it.
Bytes packet(const ProtocolSpec& spec, const Bytes& golden) {
    Bytes out;
    for (const char c : spec.magic) out.push_back(uint8_t(c));
    return out + golden;
}

Bytes list_packet(const ProtocolSpec& spec) {
    Bytes out = packet(spec, kListStart);
    out.resize(kListRequestBytes, 0);
    return out;
}

SessionInfo session(bool running = false, const std::string& version = "") {
    SessionInfo info;
    info.key = kKey;
    info.players = 3;
    info.max_players = 4;
    info.mode = 1;
    info.game_version = 0x01020304;
    info.name = "Golden";
    info.running = running;
    info.version = version;
    return info;
}

RegisteredMsg registered(bool hides_running = false) {
    return {0x0A0B0C0D, 0x1234, kHostIp, 0x6677, hides_running};
}

ListingMsg listing(const std::string& second_version = "") {
    ListingMsg msg;
    msg.page = 0x0102;
    msg.pages = 0x0304;
    msg.total = 0x0506;
    msg.entries.push_back({0x0A0B0C0D, kHostIp, 0x6677, 2, 6, 1, 0x01020304, 0xFDE8, "Golden"});
    msg.entries.push_back({0x0E0F1011, kPlayerIp, 0x1234, 1, 4, 2, 0x05060708, 0x0041, "Zwei", second_version});
    return msg;
}

const AddressMsg kHost{0x0A0B0C0D, kHostIp, 0x6677};
const AddressMsg kPlayer{0x0E0F1011, kPlayerIp, 0x1234};

bool same(const SessionInfo& a, const SessionInfo& b) {
    return a.key == b.key && a.players == b.players && a.max_players == b.max_players && a.mode == b.mode &&
           a.game_version == b.game_version && a.name == b.name && a.running == b.running && a.version == b.version;
}

bool same(const RegisteredMsg& a, const RegisteredMsg& b) {
    return a.id == b.id && a.refresh_seconds == b.refresh_seconds && a.seen_ip == b.seen_ip &&
           a.seen_port == b.seen_port && a.hides_running == b.hides_running;
}

bool same(const ListingEntry& a, const ListingEntry& b) {
    return a.id == b.id && a.ip == b.ip && a.port == b.port && a.players == b.players &&
           a.max_players == b.max_players && a.mode == b.mode && a.game_version == b.game_version &&
           a.age_seconds == b.age_seconds && a.name == b.name && a.version == b.version;
}

bool same(const ListingMsg& a, const ListingMsg& b) {
    if (a.page != b.page || a.pages != b.pages || a.total != b.total || a.entries.size() != b.entries.size())
        return false;
    for (size_t i = 0; i < a.entries.size(); ++i)
        if (!same(a.entries[i], b.entries[i])) return false;
    return true;
}

bool same(const AddressMsg& a, const AddressMsg& b) {
    return a.id == b.id && a.ip == b.ip && a.port == b.port;
}

// Everything a packet can carry, start values that no golden packet has.
struct Decoded {
    LobbyHeader header;
    SessionInfo session;
    RegisteredMsg registered;
    ListingMsg listing;
    AddressMsg address;
    uint64_t number = 0;  // key of Unregister, page of List, id of Join, reason of Refused

    Decoded() {
        session.running = true;
        session.version = "stale";
        registered.hides_running = true;
    }
};

// Reads a packet like a client or a server does. false: refused.
bool decode(const ProtocolSpec& spec, const Bytes& bytes, Decoded* out) {
    WireReader reader(bytes.data(), bytes.size());
    if (!is_lobby_packet(spec, bytes.data(), bytes.size()) || !read_lobby_header(spec, reader, &out->header))
        return false;
    switch (out->header.type) {
        case LobbyMsg::Register:
            return decode_register(spec, reader, &out->session);
        case LobbyMsg::Registered:
            return decode_registered(spec, reader, &out->registered);
        case LobbyMsg::Listing:
            return decode_listing(spec, reader, &out->listing);
        case LobbyMsg::JoinInfo:
        case LobbyMsg::Introduce:
            return decode_address_msg(reader, &out->address);
        case LobbyMsg::Unregister:
            out->number = reader.u64();
            return reader.ok();
        case LobbyMsg::List:
            out->number = reader.u16();
            return reader.ok() && bytes.size() >= kListRequestBytes;
        case LobbyMsg::Join:
            out->number = reader.u32();
            return reader.ok();
        case LobbyMsg::Refused:
            out->number = reader.u8();
            return reader.ok();
    }
    return false;
}

bool opens(const ProtocolSpec& spec, const Bytes& bytes, LobbyMsg type, Decoded* out) {
    return decode(spec, bytes, out) && out->header.type == type && out->header.nonce == kNonce;
}

// The packets both specs have, with the golden bytes.
std::vector<Bytes> base_packets(const ProtocolSpec& spec) {
    return {packet(spec, kRegister), packet(spec, kRegistered), packet(spec, kUnregister),
            list_packet(spec),       packet(spec, kListing),    packet(spec, kJoin),
            packet(spec, kJoinInfo), packet(spec, kIntroduce),  packet(spec, kRefused)};
}

void check_base_encoders(const ProtocolSpec& spec) {
    const std::string name = std::string(" of ") + spec.game;
    check(encode_register(spec, kNonce, session()) == packet(spec, kRegister), "Register" + name);
    check(encode_registered(spec, kNonce, registered()) == packet(spec, kRegistered), "Registered" + name);
    check(encode_unregister(spec, kNonce, kKey) == packet(spec, kUnregister), "Unregister" + name);
    check(encode_list(spec, kNonce, 0x0102) == list_packet(spec), "List" + name);
    check(encode_listing(spec, kNonce, listing()) == packet(spec, kListing), "Listing" + name);
    check(encode_join(spec, kNonce, 0x0A0B0C0D) == packet(spec, kJoin), "Join" + name);
    check(encode_address_msg(spec, LobbyMsg::JoinInfo, kNonce, kHost) == packet(spec, kJoinInfo), "JoinInfo" + name);
    check(encode_address_msg(spec, LobbyMsg::Introduce, kNonce, kPlayer) == packet(spec, kIntroduce),
          "Introduce" + name);
    check(encode_refused(spec, kNonce, LobbyRefuse::PerAddress) == packet(spec, kRefused), "Refused" + name);
}

void check_base_decoders(const ProtocolSpec& spec) {
    const std::string name = std::string(" read by ") + spec.game;
    Decoded d;
    check(opens(spec, packet(spec, kRegister), LobbyMsg::Register, &d) && same(d.session, session()),
          "Register" + name);
    check(opens(spec, packet(spec, kRegistered), LobbyMsg::Registered, &d) && same(d.registered, registered()),
          "Registered" + name);
    check(opens(spec, packet(spec, kUnregister), LobbyMsg::Unregister, &d) && d.number == kKey, "Unregister" + name);
    check(opens(spec, list_packet(spec), LobbyMsg::List, &d) && d.number == 0x0102, "List" + name);
    check(opens(spec, packet(spec, kListing), LobbyMsg::Listing, &d) && same(d.listing, listing()), "Listing" + name);
    check(opens(spec, packet(spec, kJoin), LobbyMsg::Join, &d) && d.number == 0x0A0B0C0D, "Join" + name);
    check(opens(spec, packet(spec, kJoinInfo), LobbyMsg::JoinInfo, &d) && same(d.address, kHost), "JoinInfo" + name);
    check(opens(spec, packet(spec, kIntroduce), LobbyMsg::Introduce, &d) && same(d.address, kPlayer),
          "Introduce" + name);
    check(opens(spec, packet(spec, kRefused), LobbyMsg::Refused, &d) && d.number == uint64_t(LobbyRefuse::PerAddress),
          "Refused" + name);
}

// Cuts the packet at every length. Each part is an allocation of exactly its size, so the address sanitizer sees a read
// past the end. Returns the lengths that were accepted.
std::vector<size_t> accepted_cuts(const ProtocolSpec& spec, const Bytes& whole) {
    std::vector<size_t> accepted;
    for (size_t n = 0; n < whole.size(); ++n) {
        const Bytes part(whole.begin(), whole.begin() + std::ptrdiff_t(n));
        Decoded d;
        if (decode(spec, part, &d)) accepted.push_back(n);
    }
    return accepted;
}

}  // namespace

RE_TEST(lobby_protocol_golden_bytes) {
    check_base_encoders(kPlain);
    check_base_encoders(kState);
    check_base_decoders(kPlain);
    check_base_decoders(kState);
}

RE_TEST(lobby_protocol_golden_bytes_of_the_session_state) {
    const Bytes running = packet(kState, kRegister + kRunning);
    const Bytes running_version = packet(kState, kRegister + kRunningVersion);
    const Bytes waiting_version = packet(kState, kRegister + kWaitingVersion);
    const Bytes hides = packet(kState, kRegistered + kHidesRunning);
    const Bytes versions = packet(kState, kListing + kSecondEntryVersion);
    check(encode_register(kState, kNonce, session(true)) == running, "Register, running");
    check(encode_register(kState, kNonce, session(true, "0.7.0")) == running_version, "Register, running, version");
    check(encode_register(kState, kNonce, session(false, "0.7.0")) == waiting_version, "Register, waiting, version");
    check(encode_registered(kState, kNonce, registered(true)) == hides, "Registered, hides running games");
    check(encode_listing(kState, kNonce, listing("0.7.0")) == versions, "Listing, one entry with a version");

    Decoded d;
    check(opens(kState, running, LobbyMsg::Register, &d) && same(d.session, session(true)), "running read");
    check(opens(kState, running_version, LobbyMsg::Register, &d) && same(d.session, session(true, "0.7.0")),
          "running and version read");
    check(opens(kState, waiting_version, LobbyMsg::Register, &d) && same(d.session, session(false, "0.7.0")),
          "waiting and version read");
    check(opens(kState, hides, LobbyMsg::Registered, &d) && same(d.registered, registered(true)), "hides_running read");
    check(opens(kState, versions, LobbyMsg::Listing, &d) && same(d.listing, listing("0.7.0")), "versions read");
}

RE_TEST(lobby_protocol_without_session_state) {
    check(encode_register(kPlain, kNonce, session(true, "0.7.0")) == packet(kPlain, kRegister), "Register: no tail");
    check(encode_registered(kPlain, kNonce, registered(true)) == packet(kPlain, kRegistered), "Registered: no tail");
    check(encode_listing(kPlain, kNonce, listing("0.7.0")) == packet(kPlain, kListing), "Listing: no tail");

    // Bytes behind the known ones are ignored, whatever they are.
    Decoded d;
    check(opens(kPlain, packet(kPlain, kRegister + kRunningVersion), LobbyMsg::Register, &d) &&
              same(d.session, session()),
          "Register: a tail is not read");
    check(opens(kPlain, packet(kPlain, kRegistered + kHidesRunning), LobbyMsg::Registered, &d) &&
              same(d.registered, registered()),
          "Registered: a tail is not read");
    check(opens(kPlain, packet(kPlain, kListing + Bytes{0xff}), LobbyMsg::Listing, &d) && same(d.listing, listing()),
          "Listing: a tail is not read");
}

RE_TEST(lobby_protocol_foreign_packets) {
    for (const Bytes& good : base_packets(kState)) {
        Decoded d;
        check(!is_lobby_packet(kPlain, good.data(), good.size()) && !decode(kPlain, good, &d), "magic of another game");

        Bytes other = good;
        other[4] = 2;
        WireReader reader(other.data(), other.size());
        LobbyHeader header;
        uint16_t version = 0;
        check(is_lobby_packet(kState, other.data(), other.size()), "another version is still a lobby packet");
        check(!read_lobby_header(kState, reader, &header, &version) && version == 2, "another version is refused");
        check(!decode(kState, other, &d), "and not decoded");
    }
}

RE_TEST(lobby_protocol_cut_packets) {
    using Cuts = std::vector<size_t>;
    for (const Bytes& whole : base_packets(kPlain)) check(accepted_cuts(kPlain, whole).empty(), "cut, plain");
    for (const Bytes& whole : base_packets(kState)) check(accepted_cuts(kState, whole).empty(), "cut, session state");

    // The only valid cuts: exactly before a field that came later. That is how older programs look.
    const Bytes old_register = packet(kState, kRegister);
    const Bytes old_registered = packet(kState, kRegistered);
    const Bytes old_listing = packet(kState, kListing);
    check(accepted_cuts(kState, old_register + kRunning) == Cuts{old_register.size()}, "Register, running");
    check(accepted_cuts(kState, old_register + kRunningVersion) == Cuts{old_register.size(), old_register.size() + 1},
          "Register: before running and before the version");
    check(accepted_cuts(kState, old_registered + kHidesRunning) == Cuts{old_registered.size()}, "Registered");
    check(accepted_cuts(kState, old_listing + kSecondEntryVersion) == Cuts{old_listing.size()}, "Listing");
}

RE_TEST(lobby_protocol_largest_listing_fits) {
    ListingMsg msg;
    ListingEntry entry;
    entry.name = std::string(kMaxSessionNameBytes, 'n');
    entry.version = std::string(kMaxVersionBytes, 'v');
    msg.entries.assign(kListPageSize, entry);
    check(encode_listing(kState, kNonce, msg).size() <= kMaxDatagram, "a full page is one datagram");
}

RE_TEST(lobby_protocol_names) {
    check(std::string(lobby_msg_name(LobbyMsg::Introduce)) == "Introduce", "name of a type");
    check(std::string(lobby_refuse_text(LobbyRefuse::Full)) == "the lobby is full", "text of a reason");

    Bytes unknown = packet(kState, kJoin);
    unknown[6] = 200;
    Decoded d;
    check(!decode(kState, unknown, &d) && std::string(lobby_msg_name(d.header.type)) == "?", "a type without a name");
}
