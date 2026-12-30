// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Smacker decoder: made up films for every block kind, the palette, the ring frame, the sound and broken files.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "re/smacker.h"
#include "re/test.h"

using re::ByteView;
using re::parse_smacker_header;
using re::PcmBlock;
using re::SmackerDecoder;
using re::SmackerHeader;
using re::test::check;

namespace {

using Bytes = std::vector<uint8_t>;
using Values = std::vector<uint16_t>;

ByteView view(const Bytes& b) {
    return {b.data(), b.size()};
}

void append32(Bytes& out, uint32_t v) {
    for (int shift = 0; shift < 32; shift += 8) out.push_back(uint8_t(v >> shift));
}

void set32(Bytes& out, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) out[at + i] = uint8_t(v >> (8 * i));
}

// Lowest bit of a byte first, as the films store them.
class BitWriter {
public:
    void bit(uint32_t b) {
        if (used_ % 8 == 0) bytes_.push_back(0);
        bytes_.back() = uint8_t(bytes_.back() | (b & 1u) << (used_ % 8));
        ++used_;
    }
    void bits(uint32_t v, int n) {
        for (int i = 0; i < n; ++i) bit(v >> i);
    }
    const Bytes& bytes() const { return bytes_; }

private:
    Bytes bytes_;
    size_t used_ = 0;
};

// A Huffman tree shaped like a comb: the code of the value at place i is i ones and a zero, the last one has no zero.
template <class T>
struct Comb {
    std::vector<T> values;

    void code(BitWriter& out, T value) const {
        const size_t at = size_t(std::find(values.begin(), values.end(), value) - values.begin());
        if (at == values.size()) throw std::logic_error("test film: a value is not in the tree");
        for (size_t i = 0; i < at; ++i) out.bit(1);
        if (at + 1 < values.size()) out.bit(0);
    }
    // The shape of the tree; leaf writes what a leaf holds.
    template <class Leaf>
    void shape(BitWriter& out, Leaf leaf) const {
        for (size_t i = 0; i < values.size(); ++i) {
            if (i + 1 < values.size()) out.bit(1);
            out.bit(0);
            leaf(values[i]);
        }
    }
};

void write_byte_tree(BitWriter& out, const Comb<uint8_t>& tree) {
    out.bit(1);
    tree.shape(out, [&](uint8_t v) { out.bits(v, 8); });
    out.bit(0);
}

constexpr uint16_t kEscape0 = 0xfff0, kEscape1 = 0xfff1, kEscape2 = 0xfff2;

// Writes one of the four big trees of a film. Without values the tree is not there.
void write_big_tree(BitWriter& out, const Comb<uint16_t>& tree) {
    if (tree.values.empty()) {
        out.bit(0);
        return;
    }
    std::set<uint8_t> low_bytes, high_bytes;
    for (const uint16_t v : tree.values) {
        low_bytes.insert(uint8_t(v));
        high_bytes.insert(uint8_t(v >> 8));
    }
    const Comb<uint8_t> low{{low_bytes.begin(), low_bytes.end()}};
    const Comb<uint8_t> high{{high_bytes.begin(), high_bytes.end()}};
    out.bit(1);
    write_byte_tree(out, low);
    write_byte_tree(out, high);
    for (const uint16_t escape : {kEscape0, kEscape1, kEscape2}) out.bits(escape, 16);
    tree.shape(out, [&](uint16_t v) {
        low.code(out, uint8_t(v));
        high.code(out, uint8_t(v >> 8));
    });
    out.bit(0);
}

// Values of the Type tree: kind (0 mono, 1 full, 2 skip, 3 fill), number of blocks up to 59, fill colour.
constexpr uint16_t chain(int kind, int blocks, int colour = 0) {
    return uint16_t(kind | (blocks - 1) << 2 | colour << 8);
}

struct Frame {
    uint8_t type = 0;  // bit 0 palette, bit 1 sound track 0
    Bytes body;
};

struct Film {
    uint32_t version = 2;
    uint32_t width = 16, height = 8;
    uint32_t flags = 0;
    std::array<uint32_t, 7> audio_rate{};
    Comb<uint16_t> mmap, mclr, full, types;
    std::vector<Frame> frames;  // with the ring frame, if the flags name one

    Bytes build() const {
        BitWriter trees;
        for (const Comb<uint16_t>* tree : {&mmap, &mclr, &full, &types}) write_big_tree(trees, *tree);
        Bytes out = {'S', 'M', 'K', uint8_t('0' + version)};
        const uint32_t count = uint32_t(frames.size()) - (flags & 1);
        for (const uint32_t v : {width, height, count, 100u, flags}) append32(out, v);
        out.resize(out.size() + 7 * 4);  // sound sizes
        append32(out, uint32_t(trees.bytes().size()));
        out.resize(out.size() + 4 * 4);  // table sizes
        for (const uint32_t v : audio_rate) append32(out, v);
        append32(out, 0);  // unused
        for (const Frame& f : frames) {
            const uint32_t size = uint32_t((f.body.size() + 3) / 4 * 4);
            append32(out, size | (size ? 1u : 0u));  // bit 0: key frame
        }
        for (const Frame& f : frames) out.push_back(f.type);
        out.insert(out.end(), trees.bytes().begin(), trees.bytes().end());
        for (const Frame& f : frames) {
            out.insert(out.end(), f.body.begin(), f.body.end());
            out.resize(out.size() + (4 - f.body.size() % 4) % 4);
        }
        return out;
    }
};

// Frame body: [palette block] [sound block] video bits.
Bytes body(const Bytes& palette, const Bytes& sound, const BitWriter& video) {
    Bytes out = palette;
    if (!sound.empty()) {
        append32(out, uint32_t(sound.size() + 4));
        out.insert(out.end(), sound.begin(), sound.end());
    }
    out.insert(out.end(), video.bytes().begin(), video.bytes().end());
    return out;
}

// Two rows of 4 blocks. Frame 0 uses mono, full and fill blocks and the two values used before the last one, frame 1
// the reset of those values, a fill and skipped blocks. The second frame has a block of sound.
Film made_up_film() {
    Film film;
    film.mmap.values = {0x8421, 0x000f};
    film.mclr.values = {0x0201, 0x0b0a};
    film.full.values = {0x2120, 0x2322, 0x2524, 0x2726, 0x2928, 0x2b2a, 0x2d2c, 0x2f2e};
    film.types.values = {chain(0, 1), chain(1, 1), chain(3, 2, 9), chain(3, 1, 7), chain(2, 6), kEscape0, kEscape1};

    BitWriter first;
    const auto full_block = [&] {
        for (const uint16_t v : film.full.values) film.full.code(first, v);
    };
    film.types.code(first, chain(0, 1));  // block 0: mono
    film.mclr.code(first, 0x0201);
    film.mmap.code(first, 0x8421);
    film.types.code(first, chain(1, 1));  // block 1: full
    full_block();
    film.types.code(first, chain(3, 2, 9));  // blocks 2 and 3: fill
    film.types.code(first, kEscape1);        // block 4: the value before the last one, full
    full_block();
    film.types.code(first, kEscape1);        // blocks 5 and 6: again the one before, fill
    film.types.code(first, chain(3, 1, 7));  // block 7: fill

    BitWriter second;
    film.types.code(second, kEscape0);  // the last value starts at 0 in every frame: mono, one block
    film.mclr.code(second, 0x0b0a);
    film.mmap.code(second, 0x000f);
    film.types.code(second, chain(3, 1, 7));  // block 1
    film.types.code(second, chain(2, 6));     // blocks 2 to 7 stay

    // 6 bit colours: black, (63,0,32), (1,2,3), then 253 entries stay.
    const Bytes palette0 = {3, 0, 0, 0, 63, 0, 32, 1, 2, 3, 0xff, 0xfc};
    // Entry 0 becomes entry 2 of the palette before, entry 1 stays, the block ends early.
    const Bytes palette1 = {1, 0x40, 2, 0x80};
    film.frames = {{1, body(palette0, {}, first)}, {3, body(palette1, {1, 2, 3, 4}, second)}};
    return film;
}

Bytes picture_of(const SmackerDecoder& d) {
    return {d.pixels(), d.pixels() + size_t(d.width()) * size_t(d.height())};
}

// Block number `block` of a picture 16 pixels wide, row by row.
Bytes block_of(const Bytes& pixels, size_t block) {
    Bytes out;
    for (size_t y = 0; y < 4; ++y) {
        const size_t at = (block / 4 * 4 + y) * 16 + block % 4 * 4;
        out.insert(out.end(), pixels.begin() + at, pixels.begin() + at + 4);
    }
    return out;
}

// Reads the whole film and once more from the start. false when it is refused with a std::runtime_error, every other
// exception fails the test.
bool reads(const Bytes& film) {
    try {
        SmackerDecoder d(view(film));
        while (d.next_frame()) {
        }
        for (int i = 0; i < d.frame_count() && i < 8; ++i) d.next_frame(true);
        d.rewind();
        d.set_audio_callback([](const PcmBlock&) {});
        while (d.next_frame()) {
        }
        int rate = 0, channels = 0;
        for (int track = 0; track < 7; ++track) d.decode_audio(track, rate, channels);
    } catch (const std::runtime_error&) {
        return false;
    }
    return true;
}

using Samples = std::vector<int16_t>;

constexpr uint32_t kPacked = 0x80000000, kPresent = 0x40000000, k16Bit = 0x20000000, kStereo = 0x10000000;

// A packed sound block. The values are 16 bit samples or, with 8 bit, 0 to 255.
Bytes packed_sound(bool stereo, bool is16, const std::vector<int>& values) {
    const size_t channels = stereo ? 2 : 1;
    const size_t width = is16 ? 2 : 1;
    const auto difference = [&](size_t i) { return uint32_t(values[i]) - uint32_t(values[i - channels]); };
    std::array<std::set<uint8_t>, 4> bytes;
    for (size_t i = channels; i < values.size(); ++i)
        for (size_t b = 0; b < width; ++b) bytes[i % channels * width + b].insert(uint8_t(difference(i) >> (8 * b)));

    BitWriter out;
    out.bit(1);  // there is sound
    out.bit(stereo ? 1 : 0);
    out.bit(is16 ? 1 : 0);
    std::array<Comb<uint8_t>, 4> trees;
    for (size_t i = 0; i < channels * width; ++i) {
        trees[i].values.assign(bytes[i].begin(), bytes[i].end());
        if (trees[i].values.empty())
            out.bit(0);
        else
            write_byte_tree(out, trees[i]);
    }
    for (size_t c = channels; c-- > 0;)  // right first, high byte first
        for (size_t b = width; b-- > 0;) out.bits((uint32_t(values[c]) >> (8 * b)) & 0xff, 8);
    for (size_t i = channels; i < values.size(); ++i)
        for (size_t b = 0; b < width; ++b) trees[i % channels * width + b].code(out, uint8_t(difference(i) >> (8 * b)));

    Bytes block;
    append32(block, uint32_t(values.size() * width));
    block.insert(block.end(), out.bytes().begin(), out.bytes().end());
    return block;
}

// A film of 4x4 pixels in one colour, 100 ms per frame, with the given blocks of sound track 0.
Film sound_film(uint32_t audio_rate, const std::vector<Bytes>& blocks) {
    Film film;
    film.width = film.height = 4;
    film.audio_rate[0] = audio_rate;
    film.types.values = {chain(3, 1, 5)};
    for (const Bytes& block : blocks) film.frames.push_back({2, body({}, block, {})});
    return film;
}

struct Heard {
    int track;
    uint32_t rate;
    int channels;
    double start;
    Samples samples;

    bool operator==(const Heard& o) const {
        return track == o.track && rate == o.rate && channels == o.channels && start == o.start && samples == o.samples;
    }
};

// Lets the decoder write every block into heard.
void listen(SmackerDecoder& d, std::vector<Heard>& heard) {
    d.set_audio_callback([&heard](const PcmBlock& b) {
        const Samples samples(b.samples, b.samples + b.frames * size_t(b.channels));
        heard.push_back({b.track, b.sample_rate, b.channels, b.start_seconds, samples});
    });
}

std::vector<Heard> hear(const Bytes& film) {
    std::vector<Heard> heard;
    SmackerDecoder d(view(film));
    listen(d, heard);
    while (d.next_frame()) {
    }
    return heard;
}

Samples whole_track(const Bytes& film, int track, int rate, int channels) {
    int got_rate = -1, got_channels = -1;
    const Samples samples = SmackerDecoder(view(film)).decode_audio(track, got_rate, got_channels);
    check(got_rate == rate && got_channels == channels, "rate and channels of the whole track");
    return samples;
}

// Refused with a std::runtime_error by next_frame() with a callback and by decode_audio(), while the picture alone is
// fine.
void check_sound_refused(const Bytes& film, const std::string& what) {
    const auto refused = [](auto&& run) {
        try {
            run();
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    check(refused([&] { hear(film); }), what + " is refused through the callback");
    check(refused([&] { whole_track(film, 0, 0, 0); }), what + " is refused by decode_audio");
    SmackerDecoder silent(view(film));
    check(!refused([&] {
        while (silent.next_frame()) {
        }
    }) && silent.current_frame() == silent.frame_count() - 1,
          what + " does not matter without a callback");
}

}  // namespace

RE_TEST(smacker_decodes_two_frames) {
    const Bytes film = made_up_film().build();
    SmackerDecoder d(view(film));
    check(d.width() == 16 && d.height() == 8 && d.display_height() == 8, "size");
    check(d.frame_count() == 2 && d.frame_ms() == 100.0 && d.current_frame() == -1, "frames and time");
    check(d.total_size() == film.size(), "total size");

    Bytes longer = film;
    longer.resize(film.size() + 100, 0xab);
    check(SmackerDecoder(view(longer)).total_size() == film.size(), "total size stops at the last frame");

    const Bytes mono = {2, 1, 1, 1, 1, 2, 1, 1, 1, 1, 2, 1, 1, 1, 1, 2};
    const Bytes full = {0x22, 0x23, 0x20, 0x21, 0x26, 0x27, 0x24, 0x25, 0x2a, 0x2b, 0x28, 0x29, 0x2e, 0x2f, 0x2c, 0x2d};
    const Bytes nine(16, 9), seven(16, 7);

    check(d.next_frame() && d.current_frame() == 0, "first frame");
    const Bytes first = picture_of(d);
    const Bytes* expected[8] = {&mono, &full, &nine, &nine, &full, &nine, &nine, &seven};
    for (size_t i = 0; i < 8; ++i) check(block_of(first, i) == *expected[i], "frame 0, block " + std::to_string(i));
    check(d.palette()[0] == 0 && d.palette()[1] == 0xff0082 && d.palette()[2] == 0x04080c && d.palette()[255] == 0,
          "palette of frame 0");

    check(d.next_frame() && d.current_frame() == 1, "second frame");
    const Bytes second = picture_of(d);
    const Bytes mono2 = {11, 11, 11, 11, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10};
    check(block_of(second, 0) == mono2, "frame 1, block 0");
    check(block_of(second, 1) == seven, "frame 1, block 1");
    for (size_t i = 2; i < 8; ++i)
        check(block_of(second, i) == block_of(first, i), "frame 1, skipped block " + std::to_string(i));
    check(d.palette()[0] == 0x04080c && d.palette()[1] == 0xff0082 && d.palette()[2] == 0x04080c, "palette of frame 1");

    check(!d.next_frame() && d.current_frame() == 1, "end without loop");
    check(d.next_frame(true) && d.current_frame() == 0 && block_of(picture_of(d), 0) == mono, "loop starts again");
    d.next_frame();
    d.rewind();
    check(d.current_frame() == -1 && d.next_frame() && d.current_frame() == 0, "rewind");
}

RE_TEST(smacker_full_blocks_of_smk4) {
    Film film;
    film.version = 4;
    film.height = 4;
    film.full.values = {0x2120, 0x2322, 0x2524, 0x2726, 0x2928, 0x2b2a, 0x2d2c, 0x2f2e};
    film.types.values = {chain(1, 1), chain(1, 2)};
    BitWriter video;
    const auto value = [&](int v) { film.full.code(video, uint16_t(v)); };
    film.types.code(video, chain(1, 1));
    video.bit(0);
    video.bit(0);  // every pixel
    for (const uint16_t v : film.full.values) value(v);
    film.types.code(video, chain(1, 2));
    video.bit(1);  // doubled, one choice for both blocks
    for (const int v : {0x2120, 0x2322, 0x2524, 0x2726}) value(v);
    film.types.code(video, chain(1, 1));
    video.bit(0);
    video.bit(1);  // every line twice
    for (const int v : {0x2928, 0x2b2a, 0x2d2c, 0x2f2e}) value(v);
    film.frames = {{0, body({}, {}, video)}};

    const Bytes bytes = film.build();
    SmackerDecoder d(view(bytes));
    check(d.header().version == 4 && d.next_frame(), "an SMK4 film");
    const Bytes pixels = picture_of(d);
    check(block_of(pixels, 0) ==
              Bytes{0x22, 0x23, 0x20, 0x21, 0x26, 0x27, 0x24, 0x25, 0x2a, 0x2b, 0x28, 0x29, 0x2e, 0x2f, 0x2c, 0x2d},
          "every pixel");
    check(block_of(pixels, 1) ==
              Bytes{0x20, 0x20, 0x21, 0x21, 0x20, 0x20, 0x21, 0x21, 0x22, 0x22, 0x23, 0x23, 0x22, 0x22, 0x23, 0x23},
          "doubled, first block");
    check(block_of(pixels, 2) ==
              Bytes{0x24, 0x24, 0x25, 0x25, 0x24, 0x24, 0x25, 0x25, 0x26, 0x26, 0x27, 0x27, 0x26, 0x26, 0x27, 0x27},
          "doubled, second block");
    check(block_of(pixels, 3) ==
              Bytes{0x2a, 0x2b, 0x28, 0x29, 0x2a, 0x2b, 0x28, 0x29, 0x2e, 0x2f, 0x2c, 0x2d, 0x2e, 0x2f, 0x2c, 0x2d},
          "every line twice");
}

RE_TEST(smacker_ring_frame_and_empty_frame) {
    Film film;
    film.width = film.height = 4;
    film.types.values = {chain(3, 1, 1), chain(3, 1, 2), chain(3, 1, 3)};
    for (const uint16_t v : film.types.values) {
        BitWriter video;
        film.types.code(video, v);
        film.frames.push_back({0, body({}, {}, video)});
    }
    Film plain = film;
    plain.frames.resize(2);
    plain.frames.push_back({0, {}});  // a frame without bytes keeps the picture
    film.flags = 1;                   // the third frame is the ring frame

    const Bytes ring_bytes = film.build();
    SmackerDecoder ring(view(ring_bytes));
    check(ring.frame_count() == 2, "the ring frame does not count");
    check(ring.next_frame(true) && ring.pixels()[0] == 1, "frame 0");
    check(ring.next_frame(true) && ring.pixels()[0] == 2, "frame 1");
    check(ring.next_frame(true) && ring.pixels()[0] == 3 && ring.current_frame() == 0, "the ring frame shows frame 0");
    check(ring.next_frame(true) && ring.pixels()[0] == 2 && ring.current_frame() == 1, "then frame 1");

    const Bytes plain_bytes = plain.build();
    SmackerDecoder d(view(plain_bytes));
    d.next_frame();
    d.next_frame();
    check(d.next_frame() && d.current_frame() == 2 && d.pixels()[15] == 2, "empty frame");
    check(d.next_frame(true) && d.current_frame() == 0 && d.pixels()[0] == 1, "without a ring frame: frame 0 again");
}

RE_TEST(smacker_header) {
    Film film = made_up_film();
    Bytes bytes = film.build();
    const SmackerHeader h = parse_smacker_header(view(bytes));
    check(h.version == 2 && h.width == 16 && h.height == 8 && h.frames == 2 && !h.has_ring_frame(), "header");
    const auto ms = [&](uint32_t rate) {
        set32(bytes, 16, rate);
        return parse_smacker_header(view(bytes)).frame_ms();
    };
    check(ms(40) == 40.0, "milliseconds");
    check(ms(uint32_t(-4166)) == 41.66, "hundredths of a millisecond");
    check(ms(0) == 100.0, "no rate");
    check(ms(0x80000000u) > 0, "the smallest rate is still a time");
    set32(bytes, 20, 2);
    check(SmackerDecoder(view(bytes)).display_height() == 8, "interlaced is not doubled");
    set32(bytes, 20, 4);
    SmackerDecoder doubled(view(bytes));
    check(doubled.height() == 8 && doubled.display_height() == 16, "doubled in height");
}

RE_TEST(smacker_refuses_broken_sizes) {
    const Bytes good = made_up_film().build();
    check(reads(good), "the made up film itself is readable");
    const auto refused = [&](size_t at, uint32_t value, const std::string& what) {
        Bytes bytes = good;
        set32(bytes, at, value);
        check(!reads(bytes), what + " " + std::to_string(value) + " is refused");
    };
    refused(0, 0x334b4d53, "signature");
    for (const uint32_t v : {0u, 6u, 4100u, 0xfffffffcu}) {
        refused(4, v, "width");
        refused(8, v, "height");
    }
    for (const uint32_t v : {0u, 100001u, 0xffffffffu}) refused(12, v, "number of frames");
    for (const uint32_t v : {uint32_t(good.size()), 0xffffffffu}) refused(52, v, "size of the trees");
    for (const uint32_t v : {uint32_t(good.size()), 0xfffffffcu}) {
        refused(104, v, "first frame size");
        refused(108, v, "second frame size");
    }
    refused(104, 4, "frame cut to its first word");

    // Frame sizes that add up to more than 4 GB must not wrap round to something in the file.
    Bytes huge = good;
    set32(huge, 104, 0x80000000u);
    set32(huge, 108, 0x80000000u);
    check(!reads(huge), "sizes of 4 GB together are refused");

    const Film film = made_up_film();
    const auto with_frame = [&](size_t index, size_t at, uint8_t value, const std::string& what) {
        Film broken = film;
        broken.frames[index].body[at] = value;
        check(!reads(broken.build()), what + " is refused");
    };
    with_frame(0, 0, 0, "a palette block without length");
    with_frame(0, 0, 0xff, "a palette block longer than its frame");
    with_frame(1, 4, 0xff, "a sound block longer than its frame");
    with_frame(1, 4, 3, "a sound block shorter than its length");

    Film copy = film;
    copy.frames[0].body[1] = 0x7f;  // copy 64 entries
    copy.frames[0].body[2] = 0xff;  // from entry 255
    check(!reads(copy.build()), "a palette copy past the last entry is refused");

    Film deep = film;
    deep.types.values.clear();
    for (int i = 0; i < 40; ++i) deep.types.values.push_back(uint16_t(i));
    check(!reads(deep.build()), "a tree deeper than 32 is refused");
}

// The film plays up to the broken frame.
RE_TEST(smacker_film_ends_early) {
    Film film = made_up_film();
    film.frames[1].body[0] = 0xff;  // the palette of the last frame is longer than the frame
    const Bytes bytes = film.build();
    SmackerDecoder d(view(bytes));
    check(d.next_frame(), "the first frame");
    bool refused = false;
    try {
        d.next_frame();
    } catch (const std::runtime_error&) {
        refused = true;
    }
    check(refused && d.current_frame() == 0, "the broken frame is refused");
}

// Every copy has the exact size of its bytes, so that the address sanitizer sees a read behind them.
RE_TEST(smacker_refuses_every_cut) {
    const Bytes good = made_up_film().build();
    for (size_t size = 0; size < good.size(); ++size) {
        const Bytes cut(good.begin(), good.begin() + size);
        check(!reads(cut), "cut at " + std::to_string(size) + " is refused");
    }
}

RE_TEST(smacker_survives_damage) {
    const Bytes sound = packed_sound(true, true, {1, 2, 300, -4, 5, 6, 7000, 8});
    const Bytes with_sound = sound_film(kPresent | kPacked | k16Bit | kStereo | 22050, {sound, sound}).build();
    std::mt19937 random(0x5eed);
    for (const Bytes& good : {made_up_film().build(), with_sound}) {
        check(reads(good), "the undamaged film is readable");
        for (int round = 0; round < 3000; ++round) {
            Bytes bytes = good;
            for (uint32_t n = random() % 4 + 1; n > 0; --n) bytes[random() % bytes.size()] = uint8_t(random());
            // A damaged size field may ask for a large picture: keep it small, the sizes have their own case.
            bytes[5] = bytes[9] = 0;
            reads(bytes);
        }
    }
    check(true, "no crash and only std::runtime_error");
}

RE_TEST(smacker_sound_16_bit_stereo) {
    const std::vector<int> first = {1000, -1000, 1001, -1300, 32767, -32768, -32768, 32767};
    const std::vector<int> second = {-5, 6, 250, 6};
    const Bytes film = sound_film(kPresent | kPacked | k16Bit | kStereo | 22050,
                                  {packed_sound(true, true, first), packed_sound(true, true, second)})
                           .build();
    const Samples a(first.begin(), first.end()), b(second.begin(), second.end());
    check(hear(film) == std::vector<Heard>{{0, 22050, 2, 0.0, a}, {0, 22050, 2, 0.1, b}}, "blocks of the callback");
    Samples both = a;
    both.insert(both.end(), b.begin(), b.end());
    check(whole_track(film, 0, 22050, 2) == both, "the whole track");

    const re::SmackerAudioTrack track = SmackerDecoder(view(film)).audio_track(0);
    check(track.present && track.compressed && track.is16 && track.stereo && track.rate == 22050, "track 0");
    for (const int index : {-1, 1, 6, 7})
        check(!SmackerDecoder(view(film)).audio_track(index).present, "no track " + std::to_string(index));
    check(whole_track(film, 1, 0, 1).empty() && whole_track(film, 7, 0, 1).empty(), "a missing track is empty");
}

RE_TEST(smacker_sound_8_bit_mono) {
    const Bytes film = sound_film(kPresent | kPacked | 11025, {packed_sound(false, false, {128, 129, 0, 255, 100}),
                                                               packed_sound(false, false, {127})})
                           .build();
    const Samples a = {0, 256, -32768, 32512, -7168}, b = {-256};
    check(hear(film) == std::vector<Heard>{{0, 11025, 1, 0.0, a}, {0, 11025, 1, 0.1, b}}, "blocks of the callback");
    check(whole_track(film, 0, 11025, 1) == Samples{0, 256, -32768, 32512, -7168, -256}, "the whole track");
}

RE_TEST(smacker_sound_8_bit_stereo_and_16_bit_mono) {
    const Bytes stereo =
        sound_film(kPresent | kPacked | kStereo | 8000, {packed_sound(true, false, {128, 0, 130, 1, 129, 255})})
            .build();
    check(whole_track(stereo, 0, 8000, 2) == Samples{0, -32768, 512, -32512, 256, 32512}, "8 bit stereo");
    const Bytes mono =
        sound_film(kPresent | kPacked | k16Bit | 8000, {packed_sound(false, true, {-300, 0, 12345})}).build();
    check(whole_track(mono, 0, 8000, 1) == Samples{-300, 0, 12345}, "16 bit mono");
}

RE_TEST(smacker_sound_not_packed) {
    const Bytes eight = sound_film(kPresent | 11025, {{128, 0, 255, 129}}).build();
    check(whole_track(eight, 0, 11025, 1) == Samples{0, -32768, 32512, 256}, "8 bit");
    const Bytes sixteen = sound_film(kPresent | k16Bit | kStereo | 11025, {{1, 0, 0xff, 0xff, 0, 0x80, 2, 1}}).build();
    const Samples expected = {1, -1, -32768, 258};
    check(whole_track(sixteen, 0, 11025, 2) == expected, "16 bit stereo");
    check(hear(sixteen) == std::vector<Heard>{{0, 11025, 2, 0.0, expected}}, "16 bit stereo through the callback");
}

// Tracks 0 and 2 in one frame, the header does not know track 1.
RE_TEST(smacker_sound_of_several_tracks) {
    Film film = sound_film(kPresent | 11025, {{}});
    film.audio_rate[2] = kPresent | kPacked | k16Bit | 22050;
    Bytes blocks;
    for (const Bytes& block : {Bytes{128, 129}, Bytes{9, 9, 9, 9, 9}, packed_sound(false, true, {7, 8, 9})}) {
        append32(blocks, uint32_t(block.size() + 4));
        blocks.insert(blocks.end(), block.begin(), block.end());
    }
    film.frames = {{2 | 4 | 8, blocks}};
    const Bytes bytes = film.build();
    check(hear(bytes) == std::vector<Heard>{{0, 11025, 1, 0.0, {0, 256}}, {2, 22050, 1, 0.0, {7, 8, 9}}},
          "both tracks");
    check(whole_track(bytes, 2, 22050, 1) == Samples{7, 8, 9}, "the later track alone");
}

RE_TEST(smacker_sound_time_goes_on_in_a_loop) {
    Film film = sound_film(kPresent | 11025, {{128}, {129}, {130}});
    film.flags = 1;  // the third frame is the ring frame
    const Bytes bytes = film.build();
    SmackerDecoder d(view(bytes));
    std::vector<Heard> heard;
    listen(d, heard);
    for (int i = 0; i < 4; ++i) d.next_frame(true);
    d.rewind();
    d.next_frame();
    const std::vector<double> starts = {0.0, 0.1, 0.2, 0.3, 0.0};
    const Samples values = {0, 256, 512, 256, 0};
    check(heard.size() == starts.size(), "one block per frame");
    for (size_t i = 0; i < heard.size() && i < starts.size(); ++i)
        check(std::abs(heard[i].start - starts[i]) < 1e-9 && heard[i].samples == Samples{values[i]},
              "block " + std::to_string(i));
    check(whole_track(bytes, 0, 11025, 1) == Samples{0, 256}, "the whole track is without the ring frame");
}

RE_TEST(smacker_refuses_broken_sound) {
    constexpr uint32_t kFormat = kPresent | kPacked | k16Bit | kStereo | 22050;
    const Bytes good = packed_sound(true, true, {1, 2, 300, -4, 5, 600, 7, 8});
    const auto film = [&](const Bytes& block) { return sound_film(kFormat, {good, block}).build(); };
    check(hear(film(good)).size() == 2, "the block itself is fine");
    for (size_t size = 1; size < good.size(); ++size)
        check_sound_refused(film({good.begin(), good.begin() + size}), "a block cut at " + std::to_string(size));

    Bytes large = good;
    for (const uint32_t v : {(4u << 20) + 4, 0xfffffff0u}) {
        set32(large, 0, v);
        check_sound_refused(film(large), std::to_string(v) + " bytes of sound");
    }
    // One leaf per tree: the values take no bits, only the limit ends the block.
    BitWriter endless;
    endless.bits(7, 3);
    for (int i = 0; i < 4; ++i) write_byte_tree(endless, {{0}});
    endless.bits(0, 32);
    Bytes flat(4);
    flat.insert(flat.end(), endless.bytes().begin(), endless.bytes().end());
    set32(flat, 0, 4u << 20);
    check(whole_track(film(flat), 0, 22050, 2).size() == 8 + (2u << 20), "4 MB of sound in one frame are allowed");
    set32(flat, 0, (4u << 20) + 4);
    check_sound_refused(film(flat), "more than 4 MB of silence");

    BitWriter deep;
    deep.bits(7, 3);
    Comb<uint8_t> tree;
    for (int i = 0; i < 40; ++i) tree.values.push_back(uint8_t(i));
    write_byte_tree(deep, tree);
    Bytes too_deep(4, 0);
    too_deep.insert(too_deep.end(), deep.bytes().begin(), deep.bytes().end());
    check_sound_refused(film(too_deep), "a tree deeper than 32");

    check_sound_refused(film(packed_sound(false, true, {1, 2})), "mono in a stereo track");
    check_sound_refused(film(packed_sound(true, false, {1, 2})), "8 bit in a 16 bit track");
    check(hear(film({0, 0, 0, 0, 0})).size() == 1, "a block that says it has no sound gives none");
}

// 2^26 samples are the limit for a whole track, played frame by frame the film has none.
RE_TEST(smacker_limits_a_whole_track) {
    BitWriter silence;
    silence.bits(1, 3);
    write_byte_tree(silence, {{0}});
    silence.bits(128, 8);
    Bytes block(4);
    set32(block, 0, 4u << 20);
    block.insert(block.end(), silence.bytes().begin(), silence.bytes().end());
    const Bytes film = sound_film(kPresent | kPacked | 22050, std::vector<Bytes>(17, block)).build();
    bool refused = false;
    try {
        whole_track(film, 0, 22050, 1);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    check(refused, "17 x 4 M samples are refused");
}

RE_TEST(smacker_finds_films_in_one_file) {
    const Bytes one = made_up_film().build();
    const Bytes two = sound_film(kPresent | 11025, {{128, 129}}).build();
    const auto find = [](const Bytes& file) { return re::find_smacker_movies(view(file)); };
    Bytes file = one;
    file.insert(file.end(), two.begin(), two.end());
    check(find(file) == std::vector<size_t>{0, one.size()}, "two films in a row");

    Bytes container = {'F', 'E', 'S', 'M', 'K', '2', 'S', 'M', 'K'};  // a signature by chance
    container.insert(container.end(), one.begin(), one.end());
    container.insert(container.end(), 1001, 0x53);
    const size_t second = container.size();
    container.insert(container.end(), two.begin(), two.end());
    check(find(container) == std::vector<size_t>{9, second}, "other data around the films");
    container.pop_back();
    check(find(container) == std::vector<size_t>{9}, "a film that is cut short is left out");
    check(find({}).empty() && find(Bytes(500, 'S')).empty(), "no film");
}
