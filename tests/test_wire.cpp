// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Datagram bytes: writer, reader and the name filter.
#include <cstdint>
#include <string>
#include <vector>

#include "re/test.h"
#include "re/wire.h"

using re::net::clean_name;
using re::net::WireReader;
using re::net::WireWriter;
using re::test::check;

RE_TEST(wire_numbers_and_text_read_back) {
    WireWriter w;
    w.u8(0xab);
    w.u16(0xbeef);
    w.u32(0xdeadbeef);
    w.u64(0x0123456789abcdefULL);
    w.text("hello");
    w.text("");
    w.bytes({1, 2, 3});
    const std::vector<uint8_t> data = w.take();
    WireReader r(data.data(), data.size());
    check(r.u8() == 0xab, "u8");
    check(r.u16() == 0xbeef, "u16");
    check(r.u32() == 0xdeadbeef, "u32");
    check(r.u64() == 0x0123456789abcdefULL, "u64");
    check(r.text() == "hello", "text");
    check(r.text().empty(), "empty text");
    check(r.rest() == std::vector<uint8_t>({1, 2, 3}), "rest");
    check(r.ok() && r.remaining() == 0, "all read");
}

RE_TEST(wire_exact_bytes_and_padding) {
    WireWriter w;
    w.u16(0x1234);
    w.u32(0x12345678);
    w.pad_to(8);
    w.pad_to(4);  // never cuts
    check(w.size() == 8, "size");
    check(w.take() == std::vector<uint8_t>({0x34, 0x12, 0x78, 0x56, 0x34, 0x12, 0, 0}), "little-endian bytes");
}

RE_TEST(wire_long_text_is_cut) {
    WireWriter w;
    w.text(std::string(300, 'x'));
    const std::vector<uint8_t> data = w.take();
    check(data.size() == 256 && data[0] == 255, "length byte and 255 bytes");
    WireReader r(data.data(), data.size());
    check(r.text() == std::string(255, 'x'), "read back");
}

RE_TEST(wire_read_past_the_end) {
    const std::vector<uint8_t> data = {7, 8, 9};
    WireReader r(data.data(), data.size());
    check(r.u32() == 0 && !r.ok(), "too short gives 0");
    check(r.u8() == 0, "stays 0");
    check(r.rest().empty(), "no rest after a failure");

    const std::vector<uint8_t> cut = {5, 'a'};
    WireReader t(cut.data(), cut.size());
    check(t.text().empty() && !t.ok(), "cut text");
}

RE_TEST(wire_clean_name) {
    check(clean_name("A\tb\n\x01 c\x7f", 32) == "Ab c", "control characters are dropped");
    check(clean_name("J\xc3\xbcrgen\x80\xff", 32) == "Jrgen", "every byte above 0x7e is dropped");
    check(clean_name("abcdef", 3) == "abc", "cut");
    check(clean_name("", 8).empty(), "empty");
}
