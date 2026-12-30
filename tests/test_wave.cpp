// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// WAV reader: the tolerance rules, IMA ADPCM, streaming and seeking, cut and damaged files.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <exception>
#include <random>
#include <string>
#include <vector>

#include "re/test.h"
#include "re/wave.h"

using re::ByteView;
using re::decode_ima_block;
using re::decode_wave;
using re::encode_wav;
using re::ImaState;
using re::WaveDecoder;
using re::WaveInfo;
using re::test::check;

namespace {

using Bytes = std::vector<uint8_t>;

ByteView view(const Bytes& b) {
    return {b.data(), b.size()};
}

void put(Bytes& out, uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) out.push_back(uint8_t(v >> (8 * i)));
}

struct Chunk {
    const char* tag;
    Bytes body;
};

// RIFF/WAVE with these chunks, padded to even lengths, lengths as they are.
Bytes riff(const std::vector<Chunk>& chunks) {
    Bytes body = {'W', 'A', 'V', 'E'};
    for (const Chunk& c : chunks) {
        body.insert(body.end(), c.tag, c.tag + 4);
        put(body, uint32_t(c.body.size()), 4);
        body.insert(body.end(), c.body.begin(), c.body.end());
        if (c.body.size() & 1) body.push_back(0);
    }
    Bytes out = {'R', 'I', 'F', 'F'};
    put(out, uint32_t(body.size()), 4);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

Chunk fmt_pcm(uint16_t channels, uint32_t rate, uint16_t bits) {
    Bytes b;
    put(b, 1, 2);
    put(b, channels, 2);
    put(b, rate, 4);
    put(b, rate * channels * (bits / 8u), 4);
    put(b, channels * (bits / 8u), 2);
    put(b, bits, 2);
    return {"fmt ", b};
}

Chunk fmt_ima(uint16_t channels, uint16_t block_align, uint16_t per_block) {
    Bytes b;
    put(b, 0x11, 2);
    put(b, channels, 2);
    put(b, 22050, 4);
    put(b, 0, 4);
    put(b, block_align, 2);
    put(b, 4, 2);
    put(b, 2, 2);
    put(b, per_block, 2);
    return {"fmt ", b};
}

Chunk fact(uint32_t frames) {
    Bytes b;
    put(b, frames, 4);
    return {"fact", b};
}

// Blocks of IMA ADPCM with a head per channel and seeded random codes.
Bytes ima_blocks(uint16_t channels, uint16_t block_align, int blocks) {
    std::mt19937 rng(7);
    Bytes out;
    for (int i = 0; i < blocks; ++i) {
        for (uint16_t c = 0; c < channels; ++c) {
            put(out, uint16_t(int(rng() % 4000) - 2000), 2);
            put(out, rng() % 89, 1);
            put(out, 0, 1);
        }
        for (int k = 4 * channels; k < block_align; ++k) out.push_back(uint8_t(rng()));
    }
    return out;
}

bool throws(const Bytes& b) {
    try {
        decode_wave(view(b));
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

std::vector<int16_t> samples_of(const Bytes& b) {
    return decode_wave(view(b))->samples;
}

}  // namespace

RE_TEST(wave_unknown_chunks_are_skipped) {
    const Bytes file = riff({{"PAD ", {1, 2, 3}},
                             fmt_pcm(1, 22050, 16),
                             {"INFO", {4, 5}},
                             {"data", {1, 0, 2, 0}},
                             {"LIST", {6, 7, 8, 9, 10}}});
    const WaveInfo w = WaveInfo::parse(view(file));
    check(w.frames == 2 && samples_of(file) == std::vector<int16_t>({1, 2}), "only fmt and data count");
    check(w.chunks == std::vector<std::string>({"PAD ", "fmt ", "INFO", "data", "LIST"}), "chunk names in order");
}

RE_TEST(wave_fact_cuts_the_length) {
    // Mono, 8 byte blocks: 9 frames per block, the file says 12 of 18.
    const Bytes data = ima_blocks(1, 8, 2);
    const Bytes whole = riff({fmt_ima(1, 8, 9), {"data", data}});
    const Bytes cut = riff({fmt_ima(1, 8, 9), fact(12), {"data", data}});
    const Bytes more = riff({fmt_ima(1, 8, 9), fact(1000), {"data", data}});
    check(samples_of(whole).size() == 18 && samples_of(more).size() == 18, "no fact and a larger one give the blocks");
    const std::vector<int16_t> all = samples_of(whole);
    check(samples_of(cut) == std::vector<int16_t>(all.begin(), all.begin() + 12), "fact cuts");
}

// A file written without its two lengths.
RE_TEST(wave_unfinished_header) {
    const unsigned char bytes[] = {'R',  'I',  'F', 'F', 0,    0,    0, 0, 'W', 'A', 'V', 'E',  // RIFF length 0
                                   'f',  'm',  't', ' ', 16,   0,    0, 0, 1,   0,   1,   0,    // PCM, mono
                                   0x22, 0x56, 0,   0,   0x44, 0xac, 0, 0, 2,   0,   16,  0,    // 22050 Hz, 16 bit
                                   'd',  'a',  't', 'a', 0,    0,    0, 0,                      // data length 0
                                   1,    0,    2,   0,   3,    0};
    const WaveInfo w = WaveInfo::parse({bytes, sizeof(bytes)});
    check(w.frames == 3 && w.data.size == 6, "samples up to the end of the file");
}

RE_TEST(wave_data_longer_than_the_file_is_cut) {
    Bytes file = riff({fmt_pcm(1, 22050, 16), {"data", {1, 0, 2, 0, 3, 0}}});
    file.resize(file.size() - 3);  // the data chunk still says 6
    check(samples_of(file) == std::vector<int16_t>({1}), "what is there, whole frames only");
    const Bytes other = riff({fmt_pcm(1, 22050, 16), {"LIST", {1, 2, 3, 4}}});
    check(throws(Bytes(other.begin(), other.end() - 2)), "other chunks must be whole");
}

RE_TEST(wave_samples_per_block_zero_is_computed) {
    const Bytes data = ima_blocks(2, 24, 3);  // stereo: 1 + 16 / 8 * 8 = 17 frames per block
    const WaveInfo w = WaveInfo::parse(view(riff({fmt_ima(2, 24, 0), {"data", data}})));
    check(w.format.samples_per_block == 17 && w.frames == 51, "17 frames per block");
    check(
        samples_of(riff({fmt_ima(2, 24, 0), {"data", data}})) == samples_of(riff({fmt_ima(2, 24, 17), {"data", data}})),
        "same samples as with the value");
    check(throws(riff({fmt_ima(2, 24, 9), {"data", data}})), "a wrong value throws");
}

RE_TEST(wave_rate_range) {
    const auto file = [](uint32_t rate) { return riff({fmt_pcm(1, rate, 16), {"data", {1, 0}}}); };
    check(!throws(file(1000)) && !throws(file(192000)), "1000 and 192000 are read");
    check(throws(file(999)) && throws(file(192001)), "outside it throws");
}

RE_TEST(wave_pcm8_is_unsigned) {
    const Bytes file = riff({fmt_pcm(1, 11025, 8), {"data", {0, 128, 255}}});
    check(samples_of(file) == std::vector<int16_t>({-32768, 0, 127 * 256}), "middle at 128");
}

RE_TEST(wave_ima_index_is_clamped) {
    Bytes high = {0, 0, 255, 0, 0x77, 0x0f, 0, 0};
    Bytes top = high;
    top[2] = 88;
    int16_t a[9] = {}, b[9] = {};
    check(decode_ima_block(view(high), 1, a, 9) == 9 && decode_ima_block(view(top), 1, b, 9) == 9, "9 frames");
    check(std::memcmp(a, b, sizeof(a)) == 0, "index 255 counts as 88");
    ImaState s;
    s.index = 1000;
    s.step(7);
    check(s.index == 88, "the state is clamped after the step");
    s.index = -5;
    s.step(0);
    check(s.index == 0, "and from below");
}

RE_TEST(wave_ima_block_by_hand) {
    // Mono, start 0, index 0 (step 7). Code 7: 0 + 1 + 3 + 7 = 11, index 8 (step 16). Code f: 2 + 4 + 8 + 16 = 30
    // down: -19, index 16 (step 34). Code 0: 34 >> 3 = 4: -15, index 15. Code 8: 31 >> 3 = 3 down: -18.
    const uint8_t block[] = {0, 0, 0, 0, 0xf7, 0x80};
    int16_t out[5] = {};
    check(decode_ima_block({block, sizeof(block)}, 1, out, 5) == 5, "5 frames");
    check(out[0] == 0 && out[1] == 11 && out[2] == -19 && out[3] == -15 && out[4] == -18, "0 11 -19 -15 -18");

    const uint8_t longer[] = {0, 0, 0, 0, 0x77, 0x0f};  // codes 7, 7, f, 0
    check(decode_ima_block({longer, sizeof(longer)}, 1, out, 5) == 5, "5 frames");
    check(out[0] == 0 && out[1] == 11 && out[2] == 41 && out[3] == -22 && out[4] == -13, "0 11 41 -22 -13");
}

RE_TEST(wave_ima_state) {
    // Code 7 then code 0 from rest: up by 11, then by 2. Code f goes down by 11.
    ImaState s;
    check(s.step(7) == 11 && s.step(0) == 13, "up");
    ImaState t;
    check(t.step(15) == -11 && t.step(0) == -9, "down");
}

RE_TEST(wave_encode_round_trip) {
    for (uint16_t channels = 1; channels <= 2; ++channels) {
        std::vector<int16_t> in(size_t(100) * channels);
        for (size_t i = 0; i < in.size(); ++i) in[i] = int16_t(int(i) * 611 - 30000);
        const Bytes file = encode_wav(in.data(), 100, channels, 44100);
        const auto clip = decode_wave(view(file));
        check(clip->channels == channels && clip->rate == 44100 && clip->frames() == 100 && clip->samples == in,
              "same samples, " + std::to_string(channels) + " channels");
    }
    check(decode_wave(view(encode_wav(nullptr, 0, 1, 22050)))->samples.empty(), "no samples");
}

RE_TEST(wave_read_in_pieces_and_seek) {
    const Bytes pcm8 = riff({fmt_pcm(2, 22050, 8), {"data", ima_blocks(1, 100, 1)}});
    const Bytes mono = riff({fmt_ima(1, 36, 65), fact(280), {"data", ima_blocks(1, 36, 5)}});
    const Bytes stereo = riff({fmt_ima(2, 40, 33), {"data", ima_blocks(2, 40, 5)}});
    for (const Bytes* file : {&pcm8, &mono, &stereo}) {
        const std::vector<int16_t> whole = samples_of(*file);
        WaveDecoder dec(WaveInfo::parse(view(*file)));
        std::vector<int16_t> pieces, buf(size_t(7) * dec.channels());
        while (const size_t n = dec.read(buf.data(), 7))
            pieces.insert(pieces.end(), buf.begin(), buf.begin() + ptrdiff_t(n * dec.channels()));
        check(pieces == whole && dec.position() == dec.frames(), "pieces of 7 frames give the same");
        for (const uint32_t at : {uint32_t(dec.frames() / 2 + 3), uint32_t(1), uint32_t(dec.frames() - 1)}) {
            dec.seek(at);
            const size_t n = dec.read(buf.data(), 7);
            const size_t ch = dec.channels();
            check(n == (std::min)(size_t(7), size_t(dec.frames() - at)) &&
                      std::equal(buf.begin(), buf.begin() + ptrdiff_t(n * ch), whole.begin() + ptrdiff_t(at * ch)),
                  "seek to " + std::to_string(at));
        }
        dec.seek(dec.frames() + 100);
        check(dec.read(buf.data(), 7) == 0, "past the end");
        dec.rewind();
        check(dec.read(buf.data(), 1) == 1 && buf[0] == whole[0], "rewind");
    }
}

RE_TEST(wave_smpl_loops) {
    Bytes smpl(36 + 24, 0);
    smpl[28] = 9;  // the file says more loops than it has room for
    smpl[36 + 8] = 3;
    smpl[36 + 12] = 40;
    const WaveInfo w = WaveInfo::parse(view(riff({fmt_pcm(1, 22050, 16), {"smpl", smpl}, {"data", {1, 0}}})));
    check(w.loops.size() == 1 && w.loops[0].start == 3 && w.loops[0].end == 40, "one loop");
}

// Each cut is a buffer of exactly that size, so the address sanitizer sees a read past it.
RE_TEST(wave_cut_header_throws) {
    const Bytes pcm = riff({fmt_pcm(2, 22050, 16), {"data", {1, 0, 2, 0}}});
    const Bytes ima = riff({fmt_ima(1, 8, 9), fact(9), {"data", ima_blocks(1, 8, 1)}});
    for (const Bytes* file : {&pcm, &ima}) {
        const size_t head = file->size() - (file == &pcm ? 4 : 8);  // everything before the samples
        for (size_t n = 0; n < head; ++n)
            check(throws(Bytes(file->begin(), file->begin() + ptrdiff_t(n))), "cut at " + std::to_string(n));
    }
}

// Random damage ends in success or an exception, never in a crash (with the sanitizers of the CI).
RE_TEST(wave_damaged_files) {
    const std::vector<Bytes> good = {riff({fmt_pcm(2, 22050, 16), {"data", Bytes(64, 3)}}),
                                     riff({fmt_ima(2, 40, 33), fact(60), {"data", ima_blocks(2, 40, 2)}}),
                                     riff({fmt_ima(1, 36, 0), {"data", ima_blocks(1, 36, 2)}})};
    std::mt19937 rng(12345);
    int read = 0;
    for (int round = 0; round < 6000; ++round) {
        Bytes b = good[size_t(round) % good.size()];
        for (int hits = 1 + int(rng() % 4); hits > 0; --hits) b[rng() % (round % 2 ? b.size() : 48)] = uint8_t(rng());
        b.resize(rng() % 4 ? b.size() : rng() % (b.size() + 1));
        if (!throws(Bytes(b.begin(), b.end()))) ++read;
    }
    check(read > 0, "some damaged files still load");
}
