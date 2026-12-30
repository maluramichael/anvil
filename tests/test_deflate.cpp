// SPDX-License-Identifier: Apache-2.0
// re/deflate.h: round trips through re/inflate.h and the fixed output bytes of the compressor.
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "re/deflate.h"
#include "re/inflate.h"
#include "re/test.h"

namespace {

using re::ByteView;
using re::test::check;
using Bytes = std::vector<uint8_t>;

Bytes packed(const Bytes& in) {
    return re::zlib_compress(ByteView(in.data(), in.size()));
}

// Size of the packed stream, checked to unpack to the input.
size_t round_trip(const Bytes& in, const char* what) {
    const Bytes out = packed(in);
    check(re::zlib_decompress(ByteView(out.data(), out.size()), in.size(), in.size() + 1) == in, what);
    return out.size();
}

Bytes noise(size_t size, unsigned seed) {
    std::mt19937 rng(seed);
    Bytes bytes(size);
    for (uint8_t& b : bytes) b = static_cast<uint8_t>(rng());
    return bytes;
}

RE_TEST(deflate_round_trip) {
    round_trip(Bytes(), "empty input");
    round_trip(Bytes(1, 'x'), "one byte");
    check(round_trip(Bytes(1u << 20, 0), "1 MB of zeros") < 8 * 1024, "1 MB of zeros packs under 8 KB");
    check(round_trip(noise(1u << 20, 1), "1 MB of noise") < (1u << 20) / 100 * 106, "noise grows by under 6 percent");
    Bytes repeat = noise(32768, 2);
    const Bytes again = repeat;
    repeat.insert(repeat.end(), again.begin(), again.end());
    check(round_trip(repeat, "repeat at distance 32768") < 40000, "the repeat at distance 32768 is found");
}

// Taken from the function this one was moved from. A change of the compressor keeps these bytes.
RE_TEST(deflate_fixed_output) {
    const std::string text = "anvil packs this line; anvil packs that line; 0123456789 anvil!\n";
    const Bytes expected = {0x78, 0xda, 0x4b, 0xcc, 0x2b, 0xcb, 0xcc, 0x51, 0x28, 0x48, 0x4c, 0xce, 0x2e,
                            0x56, 0x28, 0xc9, 0xc8, 0x2c, 0x56, 0xc8, 0xc9, 0xcc, 0x4b, 0xb5, 0x56, 0x40,
                            0x15, 0x4e, 0x2c, 0x81, 0x0a, 0x1b, 0x18, 0x1a, 0x19, 0x9b, 0x98, 0x9a, 0x99,
                            0x5b, 0x58, 0x42, 0x54, 0x28, 0x72, 0x01, 0x00, 0xdf, 0x43, 0x14, 0xfa};
    check(packed(Bytes(text.begin(), text.end())) == expected, "the bytes of a 64 byte text");

    // 4 KiB of the letters a to h, so that there are matches.
    std::mt19937 rng(7335);
    Bytes mixed(4096);
    for (uint8_t& b : mixed) b = static_cast<uint8_t>('a' + rng() % 8);
    std::ifstream file(ANVIL_TEST_DATA "/deflate_mixed_4k.zlib", std::ios::binary);
    const Bytes stored{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    check(packed(mixed) == stored, "the bytes of 4 KiB from a fixed seed");
}

}  // namespace
