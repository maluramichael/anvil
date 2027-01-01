// SPDX-License-Identifier: Apache-2.0
// re/inflate.h against streams made by zlib (Python), damaged streams and the two checksums.
#include <algorithm>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "re/deflate.h"
#include "re/inflate.h"
#include "re/launcher/zip.h"
#include "re/test.h"

namespace {

using re::ByteView;
using re::test::check;
using Bytes = std::vector<uint8_t>;

// zlib, level 9, of lines() (dynamic Huffman block).
const uint8_t kDynamic[] = {
    0x78, 0xda, 0x9d, 0xd4, 0x5b, 0x0a, 0xc2, 0x30, 0x10, 0x85, 0xe1, 0x77, 0x57, 0x31, 0x0b, 0xf0, 0xa1, 0x33, 0xb9,
    0x35, 0xee, 0xa6, 0x62, 0xb4, 0x85, 0x34, 0x05, 0x5b, 0x74, 0xfb, 0xea, 0x02, 0x4e, 0xc0, 0xf3, 0x1c, 0x7e, 0x06,
    0x0e, 0x1f, 0xa9, 0x4b, 0x2b, 0x32, 0x5c, 0x64, 0x9e, 0xd6, 0xb5, 0x3c, 0xcf, 0x72, 0x6c, 0xed, 0xb1, 0xcb, 0xd4,
    0x6e, 0x72, 0x5f, 0x6a, 0x39, 0xcb, 0x20, 0xd7, 0xba, 0xbd, 0x77, 0xd9, 0x9a, 0x1c, 0x73, 0xf9, 0x3e, 0xbc, 0x96,
    0x7a, 0xaa, 0xbf, 0x48, 0x71, 0x94, 0x60, 0x64, 0x38, 0x52, 0x18, 0x39, 0x1c, 0x8d, 0x30, 0xf2, 0x38, 0x32, 0x18,
    0x05, 0x1c, 0x65, 0x18, 0x45, 0x1c, 0x39, 0x18, 0xa5, 0xce, 0x10, 0x78, 0xf3, 0x11, 0x57, 0x1e, 0x46, 0xb9, 0x73,
    0x0a, 0x8f, 0xae, 0x1d, 0x14, 0x01, 0x57, 0x1d, 0x15, 0x8a, 0x77, 0xd7, 0x8e, 0x8b, 0x88, 0x2b, 0x47, 0xb9, 0xf5,
    0x0c, 0x5c, 0x0d, 0x8c, 0x5c, 0x8d, 0x0c, 0x5d, 0x4d, 0x8c, 0x5d, 0x1d, 0x19, 0xbc, 0x9a, 0x19, 0xbd, 0x36, 0x50,
    0x7c, 0x4d, 0x19, 0xbf, 0x66, 0x14, 0x60, 0x73, 0x0c, 0x60, 0xf3, 0x14, 0x60, 0x0b, 0x0c, 0x60, 0x8b, 0x0c, 0x60,
    0x4b, 0xd4, 0xcf, 0x3b, 0x32, 0x80, 0x2d, 0xff, 0x09, 0xf8, 0x03, 0xd0, 0x90, 0x1a, 0x04,
};
// "abcabcabcabc hello" with fixed Huffman codes.
const uint8_t kFixed[] = {
    0x78, 0x01, 0x4b, 0x4c, 0x4a, 0x4e, 0x84, 0x21, 0x85, 0x8c, 0xd4, 0x9c, 0x9c, 0x7c, 0x00, 0x40, 0x5d, 0x06, 0xcd,
};
// The bytes 0 to 99, level 0 (stored block).
const uint8_t kStored[] = {
    0x78, 0x01, 0x01, 0x64, 0x00, 0x9b, 0xff, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b,
    0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e,
    0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31,
    0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44,
    0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57,
    0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f, 0x60, 0x61, 0x62, 0x63, 0x8b, 0x7c, 0x13, 0x57,
};
Bytes lines() {
    std::string text;
    for (int i = 0; i < 30; ++i)
        text += "line " + std::to_string(i) + ": hammer, tongs and file, " + std::to_string(i * 7 % 13) +
                " blows on the anvil\n";
    return Bytes(text.begin(), text.end());
}

Bytes hello() {
    const std::string s = "abcabcabcabc hello";
    return Bytes(s.begin(), s.end());
}

Bytes hundred() {
    Bytes out;
    for (int i = 0; i < 100; ++i) out.push_back(uint8_t(i));
    return out;
}

template <size_t N>
ByteView view(const uint8_t (&data)[N]) {
    return ByteView(data, N);
}

// The deflate stream inside a zlib stream.
template <size_t N>
ByteView raw(const uint8_t (&data)[N]) {
    return ByteView(data + 2, N - 6);
}

bool throws_on(const Bytes& stream, size_t max_size = 0) {
    try {
        re::zlib_decompress(ByteView(stream.data(), stream.size()), 0, max_size);
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

bool refused(const Bytes& stream, size_t max_size = 0) {
    Bytes out(3, 7);
    const bool ok = re::try_zlib_decompress(ByteView(stream.data(), stream.size()), max_size, &out);
    return !ok && out.empty() && throws_on(stream, max_size);
}

}  // namespace

RE_TEST(inflate_vectors) {
    check(re::zlib_decompress(view(kDynamic)) == lines(), "dynamic block");
    check(re::zlib_decompress(view(kFixed)) == hello(), "fixed block");
    check(re::zlib_decompress(view(kStored)) == hundred(), "stored block");
    check(re::inflate_raw(raw(kDynamic)) == lines(), "raw, dynamic block");
    check(re::inflate_raw(raw(kFixed)) == hello(), "raw, fixed block");
    check(re::inflate_raw(raw(kStored)) == hundred(), "raw, stored block");
    Bytes out(5, 1);
    check(re::try_inflate_raw(raw(kDynamic), 0, &out) && out == lines(), "try, raw");
    check(re::try_zlib_decompress(view(kFixed), 0, &out) && out == hello(), "try, zlib, buffer used again");
}

RE_TEST(inflate_sizes) {
    const size_t size = lines().size();
    check(re::zlib_decompress(view(kDynamic), 10).size() == size, "expected_size too small is only a hint");
    check(re::zlib_decompress(view(kDynamic), size_t(-1)).size() == size, "a hostile expected_size reserves nothing");
    check(re::zlib_decompress(view(kDynamic), 0, size).size() == size, "exactly max_size");
    const Bytes dynamic(std::begin(kDynamic), std::end(kDynamic)), stored(std::begin(kStored), std::end(kStored));
    check(refused(dynamic, size - 1), "a dynamic block above max_size");
    check(refused(dynamic, 100), "far above max_size");
    check(refused(stored, 99), "a stored block above max_size");
    const uint8_t nothing[] = {0x03, 0x00};
    check(re::inflate_raw(view(nothing)).empty(), "an empty stream");
}

RE_TEST(inflate_damaged) {
    const Bytes good(std::begin(kFixed), std::end(kFixed));
    Bytes bad = good;
    bad.back() ^= 1;
    check(refused(bad), "wrong Adler-32");
    for (size_t cut = 0; cut < good.size(); ++cut)
        check(refused(Bytes(good.begin(), good.begin() + cut)), "cut at " + std::to_string(cut));
    bad = good;
    bad[0] = 0x79;
    check(refused(bad), "wrong header");
    Bytes longer = good;
    longer.push_back(0);
    check(!throws_on(longer), "bytes behind the trailer are ignored");
    Bytes wrong_length(std::begin(kStored), std::end(kStored));
    wrong_length[5] ^= 1;
    check(refused(wrong_length), "stored block with a wrong length");
}

// Outputs far larger than the first buffer: the buffer grows with and without a size hint and stops exactly at the
// limit. Letters with short matches, then a long run (matches that overlap themselves).
RE_TEST(inflate_large_output) {
    std::mt19937 random(1950);
    Bytes in(200000);
    for (uint8_t& b : in) b = uint8_t('a' + random() % 8);
    in.insert(in.end(), 100000, 0);
    const Bytes stream = re::zlib_compress(ByteView(in.data(), in.size()));
    const ByteView packed(stream.data(), stream.size());
    const Bytes unsized = re::zlib_decompress(packed);
    check(unsized == in, "no size hint, no limit");
    // Doubling would hold up to twice the output (524288 bytes here), too much for large streams in 32 bits.
    check(unsized.capacity() <= in.size() + in.size() / 2, "the buffer grows by half its length, not doubled");
    check(re::zlib_decompress(packed, in.size(), in.size()) == in, "the exact size as hint and limit");
    check(re::zlib_decompress(packed, 0, in.size()) == in, "no size hint, exactly the limit");
    check(refused(stream, in.size() - 1), "one byte above the limit");
    Bytes out(5, 1);
    check(re::try_zlib_decompress(packed, 0, &out) && out == in, "try, a small buffer grows");
}

// Codes longer than the lookup table. 40000 values, k with the chance 2^-(k+1), packed by Python's zlib at level 9
// with Z_HUFFMAN_ONLY: the rare values get codes of 12 to 14 bits.
RE_TEST(inflate_long_codes) {
    Bytes want;
    uint32_t x = 1950;
    for (int i = 0; i < 40000; ++i) {
        x = x * 1103515245u + 12345u;
        uint32_t v = (x >> 16) | 0x8000u;
        uint8_t k = 0;
        for (; !(v & 1); v >>= 1) ++k;
        want.push_back(k);
    }
    std::ifstream file(ANVIL_TEST_DATA "/inflate_long_codes.zlib", std::ios::binary);
    const Bytes stream{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    check(!stream.empty() && re::zlib_decompress(ByteView(stream.data(), stream.size())) == want,
          "codes of 12 to 14 bits");
}

// Random damage of a valid stream: decodes or throws, never reads or writes past a buffer (address sanitizer in CI).
RE_TEST(inflate_random_damage) {
    std::mt19937 random(1951);
    int decoded = 0, refused_count = 0;
    for (int i = 0; i < 10000; ++i) {
        const ByteView source = i % 3 == 0 ? view(kDynamic) : i % 3 == 1 ? view(kFixed) : view(kStored);
        Bytes stream(source.begin(), source.end());
        const int changes = 1 + int(random() % 8);
        for (int n = 0; n < changes; ++n) stream[random() % stream.size()] = uint8_t(random());
        // Every second one without the zlib frame, whose checksum would hide a wrong result.
        const bool framed = i % 2 == 0;
        const ByteView in =
            framed ? ByteView(stream.data(), stream.size()) : ByteView(stream.data() + 2, stream.size() - 2);
        constexpr size_t kMost = 1 << 16;
        Bytes out;
        const bool ok = framed ? re::try_zlib_decompress(in, kMost, &out) : re::try_inflate_raw(in, kMost, &out);
        bool threw = false;
        try {
            if (framed)
                re::zlib_decompress(in, 0, kMost);
            else
                re::inflate_raw(in, 0, kMost);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        check(ok != threw && out.size() <= kMost, "input " + std::to_string(i));
        ++(ok ? decoded : refused_count);
    }
    check(decoded > 0 && refused_count > 0, "both outcomes happen");
}

RE_TEST(inflate_checksums) {
    check(re::crc32("123456789", 9) == 0xCBF43926u, "CRC-32 check value");
    check(re::adler32("Wikipedia", 9) == 0x11E60398u, "Adler-32 of a known text");
    check(re::crc32(nullptr, 0) == 0 && re::adler32(nullptr, 0) == 1, "nothing");
    Bytes big(20000, 0xFF);
    for (const size_t cut : {size_t(0), size_t(1), size_t(5551), size_t(5553), big.size()}) {
        check(re::crc32(big.data() + cut, big.size() - cut, re::crc32(big.data(), cut)) ==
                  re::crc32(big.data(), big.size()),
              "crc32 in two pieces");
        check(re::adler32(big.data() + cut, big.size() - cut, re::adler32(big.data(), cut)) ==
                  re::adler32(big.data(), big.size()),
              "adler32 in two pieces");
    }
    check(re::adler32(big.data(), big.size()) == 0x9F51D664u, "no overflow over many 0xFF bytes");
}

// The wrappers of the launcher keep their contract: false instead of an exception, exactly out_size bytes.
RE_TEST(inflate_zip_wrapper) {
    const ByteView fixed = raw(kFixed);
    std::string out;
    check(re::launcher::inflate_raw(fixed.data, fixed.size, 18, &out) && out == "abcabcabcabc hello", "exact size");
    check(!re::launcher::inflate_raw(fixed.data, fixed.size, 19, &out), "fewer bytes than expected");
    check(!re::launcher::inflate_raw(fixed.data, fixed.size, 17, &out), "more bytes than expected");
    check(!re::launcher::inflate_raw(fixed.data, fixed.size, 0, &out), "bytes where none are expected");
    const uint8_t nothing[] = {0x03, 0x00};
    check(re::launcher::inflate_raw(nothing, sizeof(nothing), 0, &out) && out.empty(), "an empty entry");
}
