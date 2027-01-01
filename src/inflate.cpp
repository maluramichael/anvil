// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Deflate after RFC 1951 (https://www.rfc-editor.org/rfc/rfc1951), the zlib frame after RFC 1950. Canonical Huffman
// codes are built from the code lengths as in RFC 1951 section 3.2.2. Codes of up to 11 bits are decoded in one step
// by a lookup table, longer ones from one look at 15 bits over the number of codes of each length (bit by bit alone
// was too slow for hundreds of megabytes of textures). Nothing in here throws while it reads: damage is an error text.
#include "re/inflate.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <string>

namespace re {
namespace {

constexpr int kMaxBits = 15;
constexpr const char* kShort = "input ends too early";
constexpr const char* kTooMuch = "more output than allowed";

// Reading past the end gives zero bits and sets overrun(), which the callers check.
class BitReader {
public:
    explicit BitReader(ByteView in) : in_(in) {}

    // Bits come from the lowest bit of each byte first (RFC 1951 section 3.1.1).
    uint32_t bits(int n) {
        const uint32_t v = peek(n);
        drop(n);
        return v;
    }
    // A look at the next n bits (at most 16) without using them. Zeros behind the end: a short code at the end of the
    // stream may be looked up in the table, drop checks the real length.
    uint32_t peek(int n) {
        if (bitcnt_ < n) refill();
        return bitbuf_ & ((1u << n) - 1);
    }
    void drop(int n) {
        if (n > bitcnt_) {
            overrun_ = true;
            bitbuf_ = 0;
            bitcnt_ = 0;
            return;
        }
        bitbuf_ >>= n;
        bitcnt_ -= n;
    }
    // Goes on at the next byte. peek may have fetched whole bytes ahead, they go back to the input.
    void align_to_byte() {
        pos_ -= size_t(bitcnt_ / 8);
        bitbuf_ = 0;
        bitcnt_ = 0;
    }
    // Takes n whole bytes; only after align_to_byte. nullptr if there are not that many.
    const uint8_t* take(size_t n) {
        if (n > in_.size - pos_) return nullptr;
        const uint8_t* at = in_.data + pos_;
        pos_ += n;
        return at;
    }
    size_t pos() const { return pos_; }

    // At least 24 bits, or all that are left. Four bytes in one step where there are four: the bits of the last,
    // partly taken byte above bitcnt_ are its real bits, the next refill puts the same bits there again.
    void refill() {
        if (in_.size - pos_ >= 4) {
            const uint8_t* p = in_.data + pos_;
            const uint32_t word = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
            bitbuf_ |= word << bitcnt_;
            const int bytes = (31 - bitcnt_) >> 3;
            pos_ += size_t(bytes);
            bitcnt_ += bytes * 8;
            return;
        }
        while (bitcnt_ <= 24 && pos_ < in_.size) {
            bitbuf_ |= uint32_t(in_.data[pos_++]) << bitcnt_;
            bitcnt_ += 8;
        }
    }
    bool overrun() const { return overrun_; }

private:
    ByteView in_;
    size_t pos_ = 0;
    uint32_t bitbuf_ = 0;
    int bitcnt_ = 0;
    bool overrun_ = false;
};

// Canonical Huffman code: count[l] = number of codes of length l, symbol = symbols in code order.
constexpr int kFastBits = 11;

struct Huffman {
    std::array<uint16_t, kMaxBits + 1> count{};
    std::array<uint16_t, 288> symbol{};
    // fast[kFastBits bits, reversed] = symbol << 4 | code length, 0 = the code is longer than kFastBits.
    std::array<uint16_t, 1 << kFastBits> fast{};

    bool build(const uint8_t* lengths, int n) {
        count.fill(0);
        for (int i = 0; i < n; ++i) ++count[lengths[i]];
        count[0] = 0;
        // Over-subscribed codes are damage; RFC 1951 allows incomplete ones (a single distance code).
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left = (left << 1) - count[len];
            if (left < 0) return false;
        }
        std::array<uint16_t, kMaxBits + 2> offs{};
        for (int len = 1; len <= kMaxBits; ++len) offs[len + 1] = uint16_t(offs[len] + count[len]);
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbol[offs[lengths[i]]++] = uint16_t(i);

        // The canonical code of each symbol (RFC 1951 3.2.2). The stream holds it from its highest bit, the bit reader
        // delivers from the lowest: so it goes into the table reversed.
        fast.fill(0);
        std::array<int, kMaxBits + 2> next{};
        int code = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            code = (code + count[len - 1]) << 1;
            next[len] = code;
        }
        for (int i = 0; i < n; ++i) {
            const int len = lengths[i];
            if (len == 0) continue;
            const int c = next[len]++;
            if (len > kFastBits) continue;
            int rev = 0;
            for (int b = 0; b < len; ++b) rev |= ((c >> b) & 1) << (len - 1 - b);
            for (int j = rev; j < (1 << kFastBits); j += 1 << len) fast[size_t(j)] = uint16_t((i << 4) | len);
        }
        return true;
    }

    // -1: no such code.
    int decode(BitReader& br) const {
        const uint16_t e = fast[br.peek(kFastBits)];
        if (e) {
            br.drop(e & 15);
            return e >> 4;
        }
        // Longer codes: one look at all bits a code can have, then bit by bit through the code lengths.
        const uint32_t next = br.peek(kMaxBits);
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            code |= int((next >> (len - 1)) & 1);
            const int c = count[len];
            if (code - c < first) {
                br.drop(len);
                return symbol[index + (code - first)];
            }
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        br.drop(kMaxBits);
        return -1;
    }
};

// Length and distance tables, RFC 1951 section 3.2.5.
constexpr uint16_t kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                   2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                    33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                    6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// The functions below return nullptr or what is wrong with the input.

// Makes out at least need bytes long and at most limit (need <= limit), in steps of half its length: a size per symbol
// would cost a check and a push_back for every byte. Inside the capacity reserved for the expected size the steps
// touch only a little more than the output, beyond it the new capacity is set exactly, not doubled by resize: on a
// 32-bit system the memory for a stream of hundreds of megabytes is short. The small start keeps a short result
// without a size hint from holding much more memory than it needs.
void grow(std::vector<uint8_t>& out, size_t need, size_t limit) {
    constexpr size_t kFirst = 256;
    size_t want = std::min(std::max({need, out.size() + out.size() / 2, kFirst}), limit);
    if (need <= out.capacity()) want = std::min(want, out.capacity());
    if (want > out.capacity()) out.reserve(want);
    out.resize(want);
}

// The symbols of one compressed block into out[n...]. out may be longer than n, the bytes behind n are not used yet.
const char* decode_block(BitReader& br, std::vector<uint8_t>& out, size_t& n, const Huffman& lit, const Huffman& dist,
                         size_t limit) {
    for (;;) {
        int sym = lit.decode(br);
        if (br.overrun()) return kShort;
        if (sym < 0) return "invalid Huffman code";
        if (sym < 256) {
            if (n >= limit) return kTooMuch;
            if (n == out.size()) grow(out, n + 1, limit);
            out[n++] = uint8_t(sym);
            continue;
        }
        if (sym == 256) return nullptr;
        sym -= 257;
        if (sym >= 29) return "invalid length symbol";
        const size_t len = kLenBase[sym] + br.bits(kLenExtra[sym]);
        const int dsym = dist.decode(br);
        if (dsym < 0 || dsym >= 30) return "invalid distance symbol";
        const size_t d = kDistBase[dsym] + br.bits(kDistExtra[dsym]);
        if (br.overrun()) return kShort;
        if (d > n) return "distance before the start";
        if (len > limit - n) return kTooMuch;
        if (len > out.size() - n) grow(out, n + len, limit);
        uint8_t* to = out.data() + n;
        const uint8_t* from = to - d;
        if (d >= len) {
            std::memcpy(to, from, len);
        } else {
            for (size_t i = 0; i < len; ++i) to[i] = from[i];  // they overlap: each byte may be one written just now
        }
        n += len;
    }
}

// One compressed block appended to out. limit: the most bytes out may hold.
const char* inflate_codes(BitReader& br, std::vector<uint8_t>& out, const Huffman& lit, const Huffman& dist,
                          size_t limit) {
    size_t n = out.size();
    const char* error = decode_block(br, out, n, lit, dist, limit);
    out.resize(n);
    return error;
}

const char* stored_block(BitReader& br, std::vector<uint8_t>& out, size_t limit) {
    br.align_to_byte();
    const uint8_t* head = br.take(4);
    if (!head) return kShort;
    const size_t len = size_t(head[0] | (head[1] << 8));
    const size_t check = size_t(head[2] | (head[3] << 8));
    if (len != (check ^ 0xFFFF)) return "stored block with a wrong length";
    const uint8_t* bytes = br.take(len);
    if (!bytes) return kShort;
    if (len > limit - out.size()) return kTooMuch;
    out.insert(out.end(), bytes, bytes + len);
    return nullptr;
}

void fixed_tables(Huffman& lit, Huffman& dist) {
    uint8_t lengths[288];
    int i = 0;
    for (; i < 144; ++i) lengths[i] = 8;
    for (; i < 256; ++i) lengths[i] = 9;
    for (; i < 280; ++i) lengths[i] = 7;
    for (; i < 288; ++i) lengths[i] = 8;
    lit.build(lengths, 288);
    for (i = 0; i < 30; ++i) lengths[i] = 5;
    dist.build(lengths, 30);
}

const char* dynamic_tables(BitReader& br, Huffman& lit, Huffman& dist) {
    const int nlen = int(br.bits(5)) + 257;
    const int ndist = int(br.bits(5)) + 1;
    const int ncode = int(br.bits(4)) + 4;
    if (nlen > 286 || ndist > 30) return "too many code lengths";
    static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint8_t lengths[320] = {};
    for (int i = 0; i < ncode; ++i) lengths[kOrder[i]] = uint8_t(br.bits(3));
    Huffman lencode;
    if (!lencode.build(lengths, 19)) return "over-subscribed Huffman code";

    int index = 0;
    while (index < nlen + ndist) {
        const int sym = lencode.decode(br);
        if (br.overrun()) return kShort;
        if (sym < 0) return "invalid Huffman code";
        if (sym < 16) {
            lengths[index++] = uint8_t(sym);
            continue;
        }
        uint8_t value = 0;
        int repeat = 0;
        if (sym == 16) {
            if (index == 0) return "repeat without a length before it";
            value = lengths[index - 1];
            repeat = 3 + int(br.bits(2));
        } else if (sym == 17) {
            repeat = 3 + int(br.bits(3));
        } else {
            repeat = 11 + int(br.bits(7));
        }
        if (index + repeat > nlen + ndist) return "too many code lengths";
        while (repeat--) lengths[index++] = value;
    }
    if (lengths[256] == 0) return "no code for the end of the block";
    if (!lit.build(lengths, nlen) || !dist.build(lengths + nlen, ndist)) return "over-subscribed Huffman code";
    return nullptr;
}

// Appends the whole stream to out, which is empty. *consumed: the bytes of the input that belong to the stream.
const char* inflate_stream(ByteView in, size_t max_size, std::vector<uint8_t>& out, size_t* consumed) {
    const size_t limit = max_size ? max_size : SIZE_MAX;
    BitReader br(in);
    Huffman lit, dist;
    bool last = false;
    while (!last) {
        last = br.bits(1) != 0;
        const uint32_t type = br.bits(2);
        if (br.overrun()) return kShort;
        const char* error = nullptr;
        if (type == 0) {
            error = stored_block(br, out, limit);
        } else if (type == 1) {
            fixed_tables(lit, dist);
            error = inflate_codes(br, out, lit, dist, limit);
        } else if (type == 2) {
            error = dynamic_tables(br, lit, dist);
            if (!error) error = inflate_codes(br, out, lit, dist, limit);
        } else {
            error = "block type 3 does not exist";
        }
        if (error) return error;
    }
    br.align_to_byte();  // pos() is now behind the stream
    *consumed = br.pos();
    return nullptr;
}

const char* zlib_stream(ByteView in, size_t max_size, std::vector<uint8_t>& out) {
    if (in.size < 6) return kShort;
    const uint8_t cmf = in.data[0], flg = in.data[1];
    if ((cmf & 0x0F) != 8 || ((cmf << 8) | flg) % 31 != 0 || (flg & 0x20)) return "no zlib header";
    size_t used = 0;
    if (const char* error = inflate_stream(in.from(2), max_size, out, &used)) return error;
    const size_t trailer = 2 + used;
    if (in.size - trailer < 4) return "Adler-32 is missing";
    const uint32_t stored = (uint32_t(in.data[trailer]) << 24) | (uint32_t(in.data[trailer + 1]) << 16) |
                            (uint32_t(in.data[trailer + 2]) << 8) | uint32_t(in.data[trailer + 3]);
    if (stored != adler32(out.data(), out.size())) return "Adler-32 does not match";
    return nullptr;
}

const char* raw_stream(ByteView in, size_t max_size, std::vector<uint8_t>& out) {
    size_t used = 0;
    return inflate_stream(in, max_size, out, &used);
}

using Reader = const char* (*)(ByteView, size_t, std::vector<uint8_t>&);

bool try_read(Reader read, ByteView in, size_t max_size, std::vector<uint8_t>* out) {
    out->clear();
    const char* error = nullptr;
    try {
        error = read(in, max_size, *out);
    } catch (const std::exception&) {
        error = "the output does not fit into memory";
    }
    if (error) out->clear();
    return !error;
}

std::vector<uint8_t> read_or_throw(Reader read, const char* name, ByteView in, size_t expected_size, size_t max_size) {
    std::vector<uint8_t> out;
    // Deflate gives at most 1032 bytes for one: a larger size comes from a broken file.
    constexpr size_t kMostPerByte = 1032;
    if (max_size) expected_size = std::min(expected_size, max_size);
    if (expected_size / kMostPerByte <= in.size) out.reserve(expected_size);
    if (const char* error = read(in, max_size, out)) throw std::runtime_error(std::string(name) + ": " + error);
    return out;
}

struct CrcTable {
    uint32_t value[256] = {};
    constexpr CrcTable() {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            value[i] = c;
        }
    }
};
constexpr CrcTable kCrc;

}  // namespace

std::vector<uint8_t> inflate_raw(ByteView in, size_t expected_size, size_t max_size) {
    return read_or_throw(raw_stream, "inflate", in, expected_size, max_size);
}

std::vector<uint8_t> zlib_decompress(ByteView in, size_t expected_size, size_t max_size) {
    return read_or_throw(zlib_stream, "zlib", in, expected_size, max_size);
}

bool try_inflate_raw(ByteView in, size_t max_size, std::vector<uint8_t>* out) {
    return try_read(raw_stream, in, max_size, out);
}

bool try_zlib_decompress(ByteView in, size_t max_size, std::vector<uint8_t>* out) {
    return try_read(zlib_stream, in, max_size, out);
}

uint32_t crc32(const void* data, size_t size, uint32_t crc) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    crc = ~crc;
    for (size_t i = 0; i < size; ++i) crc = kCrc.value[(crc ^ bytes[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

uint32_t adler32(const void* data, size_t size, uint32_t adler) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    uint32_t a = adler & 0xFFFF, b = adler >> 16;
    size_t i = 0;
    while (i < size) {
        // 5552 bytes do not overflow without the modulo (zlib's NMAX).
        const size_t end = i + std::min<size_t>(size - i, 5552);
        for (; i < end; ++i) {
            a += bytes[i];
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return (b << 16) | a;
}

}  // namespace re
