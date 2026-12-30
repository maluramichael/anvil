// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/wave.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace re {
namespace {

// Step sizes and index changes of the IMA recommendation (1992).
const int16_t kImaStep[89] = {7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,   21,    23,
                              25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,   73,    80,
                              88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,  253,   279,
                              307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,  876,   963,
                              1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749, 3024,  3327,
                              3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493, 10442, 11487,
                              12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
const int8_t kImaIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

// More frames than this are refused, so that frames * channels * 2 bytes fit into a size_t of 32 bit.
constexpr uint64_t kMaxFrames = UINT32_MAX / 4;

// Frames per channel that `bytes` of a block give, the head counts as the first one. Stereo needs whole groups of
// 8 bytes, mono gives two frames per byte.
uint32_t ima_frames_in(size_t bytes, uint16_t channels) {
    const size_t head = 4u * channels;
    if (bytes < head) return 0;
    const size_t body = bytes - head;
    if (channels == 1) return uint32_t(1 + body * 2);
    return uint32_t(1 + (body / (4u * channels)) * 8);
}

void parse_fmt(ByteView body, WaveInfo& w, uint16_t& tag_value) {
    if (body.size < 16) throw std::runtime_error("WAV: fmt chunk too short");
    tag_value = body.read<uint16_t>(0);
    w.format.channels = body.read<uint16_t>(2);
    w.format.rate = body.read<uint32_t>(4);
    w.format.block_align = body.read<uint16_t>(12);
    w.format.bits = body.read<uint16_t>(14);
    if (tag_value == uint16_t(WaveCodec::ImaAdpcm)) {
        // Extension: u16 length (2), u16 frames per block.
        if (body.size < 20 || body.read<uint16_t>(16) < 2)
            throw std::runtime_error("WAV: IMA fmt chunk without extension");
        w.format.samples_per_block = body.read<uint16_t>(18);
    }
}

// Head of 9 x u32 with the number of loops in the 8th, then per loop 6 x u32 (id, type, start, end, fraction, count).
void parse_loops(ByteView body, std::vector<WaveLoop>& loops) {
    if (body.size < 36) return;
    const uint32_t count = body.read<uint32_t>(28);
    for (size_t at = 36, i = 0; i < count && at + 24 <= body.size; ++i, at += 24)
        loops.push_back({body.read<uint32_t>(at + 8), body.read<uint32_t>(at + 12)});
}

// Each of the two checks its codec and returns the frames that the blocks of the data chunk give.
uint64_t finish_pcm(WaveFormat& f, size_t data_size) {
    f.codec = WaveCodec::Pcm;
    if (f.bits != 8 && f.bits != 16) throw std::runtime_error("WAV: PCM with " + std::to_string(f.bits) + " bit");
    f.block_align = uint16_t(f.channels * (f.bits / 8));
    f.samples_per_block = 1;
    return data_size / f.block_align;
}

uint64_t finish_ima(WaveFormat& f, size_t data_size) {
    f.codec = WaveCodec::ImaAdpcm;
    if (f.bits != 4) throw std::runtime_error("WAV: IMA ADPCM with " + std::to_string(f.bits) + " bit");
    if (f.block_align < 4u * f.channels) throw std::runtime_error("WAV: IMA block too small");
    const uint32_t per_block = ima_frames_in(f.block_align, f.channels);
    if ((f.samples_per_block != 0 && f.samples_per_block != per_block) || per_block > UINT16_MAX)
        throw std::runtime_error("WAV: IMA block size does not match the frames per block");
    f.samples_per_block = uint16_t(per_block);
    return uint64_t(data_size / f.block_align) * per_block + ima_frames_in(data_size % f.block_align, f.channels);
}

// Checks the format and works out block_frames and frames.
void finish_format(WaveInfo& w, uint16_t tag_value) {
    WaveFormat& f = w.format;
    if (f.channels < 1 || f.channels > 2)
        throw std::runtime_error("WAV: " + std::to_string(f.channels) + " channels not supported");
    if (f.rate < 1000 || f.rate > 192000) throw std::runtime_error("WAV: implausible rate " + std::to_string(f.rate));
    if (tag_value != uint16_t(WaveCodec::Pcm) && tag_value != uint16_t(WaveCodec::ImaAdpcm))
        throw std::runtime_error("WAV: format " + std::to_string(tag_value) + " not supported");

    const uint64_t block_frames =
        tag_value == uint16_t(WaveCodec::Pcm) ? finish_pcm(f, w.data.size) : finish_ima(f, w.data.size);
    if (block_frames > kMaxFrames) throw std::runtime_error("WAV: too long");
    w.block_frames = uint32_t(block_frames);
    w.frames = (w.has_fact && w.fact_frames < w.block_frames) ? w.fact_frames : w.block_frames;
}

// The chunks from byte 12 to end, into w. A data chunk that reaches further is cut to end.
void read_chunks(ByteView riff, size_t end, bool unfinished, WaveInfo& w, uint16_t& tag_value) {
    bool have_fmt = false, have_data = false;
    size_t pos = 12;
    while (pos + 8 <= end) {
        const std::string tag(reinterpret_cast<const char*>(riff.data + pos), 4);
        size_t size = riff.read<uint32_t>(pos + 4);
        const size_t left = end - pos - 8;
        if (tag == "data" && ((unfinished && size == 0) || size > left)) size = left;
        if (size > left) throw std::runtime_error("WAV: chunk \"" + tag + "\" reaches past the end of the file");
        const ByteView body = riff.sub(pos + 8, size);
        w.chunks.push_back(tag);
        if (tag == "fmt ") {
            parse_fmt(body, w, tag_value);
            have_fmt = true;
        } else if (tag == "fact" && size >= 4) {
            w.has_fact = true;
            w.fact_frames = body.read<uint32_t>(0);
        } else if (tag == "data") {
            w.data = body;
            have_data = true;
        } else if (tag == "smpl") {
            parse_loops(body, w.loops);
        }
        pos += 8 + size + (size & 1u);  // chunks are padded to even lengths
    }
    if (!have_fmt || !have_data) throw std::runtime_error("WAV: fmt or data chunk missing");
}

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i)));
}
void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(uint8_t(v));
    out.push_back(uint8_t(v >> 8));
}
void put_tag(std::vector<uint8_t>& out, const char* tag) {
    out.insert(out.end(), tag, tag + 4);
}

}  // namespace

WaveInfo WaveInfo::parse(ByteView riff) {
    if (riff.size < 12 || std::memcmp(riff.data, "RIFF", 4) != 0 || std::memcmp(riff.data + 8, "WAVE", 4) != 0)
        throw std::runtime_error("WAV: no RIFF/WAVE head");
    // The RIFF length counts from byte 8, if it is too large the file ends first. A length of 0 is a head that was
    // never finished: the data chunk then has length 0 too and the samples follow up to the end of the file.
    const uint32_t riff_size = riff.read<uint32_t>(4);
    const bool unfinished = riff_size == 0;
    const size_t end = (!unfinished && riff_size <= riff.size - 8) ? size_t(riff_size) + 8 : riff.size;

    WaveInfo w;
    uint16_t tag_value = 0;
    read_chunks(riff, end, unfinished, w, tag_value);
    finish_format(w, tag_value);
    return w;
}

int16_t ImaState::step(unsigned nibble) {
    const int s = kImaStep[(std::max)(0, (std::min)(88, index))];  // a caller may set any index
    int diff = s >> 3;
    if (nibble & 1) diff += s >> 2;
    if (nibble & 2) diff += s >> 1;
    if (nibble & 4) diff += s;
    predictor += (nibble & 8) ? -diff : diff;
    predictor = (std::max)(-32768, (std::min)(32767, predictor));
    index = (std::max)(0, (std::min)(88, index + kImaIndex[nibble & 7]));
    return int16_t(predictor);
}

size_t decode_ima_block(ByteView block, uint16_t channels, int16_t* out, size_t max_frames) {
    if (channels < 1 || channels > 2) throw std::runtime_error("WAV: IMA block needs 1 or 2 channels");
    const size_t frames = (std::min)(size_t(ima_frames_in(block.size, channels)), max_frames);
    if (frames == 0) return 0;
    ImaState ch[2];
    for (uint16_t c = 0; c < channels; ++c) {
        ch[c].predictor = block.read<int16_t>(4u * c);
        ch[c].index = (std::min)(88, int(block.read<uint8_t>(4u * c + 2)));
        out[c] = int16_t(ch[c].predictor);
    }
    const uint8_t* p = block.data + 4u * channels;
    if (channels == 1) {
        for (size_t i = 1; i < frames; i += 2) {
            const uint8_t b = *p++;
            out[i] = ch[0].step(b & 0x0f);
            if (i + 1 < frames) out[i + 1] = ch[0].step(b >> 4);
        }
    } else {
        // Per group 4 bytes of the left channel (8 frames), then 4 bytes of the right one.
        for (size_t first = 1; first < frames; first += 8) {
            for (uint16_t c = 0; c < channels; ++c) {
                for (size_t k = 0; k < 4; ++k) {
                    const uint8_t b = *p++;
                    const size_t i = first + 2 * k;
                    if (i < frames) out[i * channels + c] = ch[c].step(b & 0x0f);
                    if (i + 1 < frames) out[(i + 1) * channels + c] = ch[c].step(b >> 4);
                }
            }
        }
    }
    return frames;
}

WaveDecoder::WaveDecoder(WaveInfo info) : info_(std::move(info)) {
    if (info_.format.codec == WaveCodec::ImaAdpcm)
        block_.resize(size_t(info_.format.samples_per_block) * info_.format.channels);
}

void WaveDecoder::load_block(uint32_t index) {
    if (block_index_ == index) return;
    const WaveFormat& f = info_.format;
    const size_t offset = size_t(index) * f.block_align;
    const size_t bytes = (std::min)(size_t(f.block_align), info_.data.size - offset);
    block_count_ = decode_ima_block(info_.data.sub(offset, bytes), f.channels, block_.data(), f.samples_per_block);
    block_index_ = index;
}

size_t WaveDecoder::read(int16_t* out, size_t frames) {
    const WaveFormat& f = info_.format;
    const uint16_t ch = f.channels;
    frames = (std::min)(frames, size_t(info_.frames - pos_));
    size_t done = 0;
    while (done < frames) {
        if (f.codec == WaveCodec::Pcm) {
            const size_t count = frames - done;
            const uint8_t* src = info_.data.data + size_t(pos_) * f.block_align;
            if (f.bits == 16) {
                std::memcpy(out + done * ch, src, count * ch * 2);
            } else {
                // 8 bit WAV is unsigned with the middle at 128.
                for (size_t i = 0; i < count * ch; ++i) out[done * ch + i] = int16_t((int(src[i]) - 128) * 256);
            }
            done += count;
            pos_ += uint32_t(count);
        } else {
            load_block(pos_ / f.samples_per_block);
            const size_t within = pos_ % f.samples_per_block;
            if (within >= block_count_) throw std::runtime_error("WAV: IMA block shorter than expected");
            const size_t count = (std::min)(frames - done, block_count_ - within);
            std::memcpy(out + done * ch, block_.data() + within * ch, count * ch * 2);
            done += count;
            pos_ += uint32_t(count);
        }
    }
    return done;
}

void WaveDecoder::seek(uint32_t frame) {
    pos_ = (std::min)(frame, info_.frames);
}

std::shared_ptr<const SoundClip> decode_wave(ByteView riff) {
    WaveDecoder dec(WaveInfo::parse(riff));
    auto clip = std::make_shared<SoundClip>();
    clip->rate = dec.info().format.rate;
    clip->channels = dec.channels();
    clip->samples.resize(size_t(dec.frames()) * dec.channels());
    const size_t got = dec.read(clip->samples.data(), dec.frames());
    if (got != dec.frames()) throw std::runtime_error("WAV: fewer frames decoded than announced");
    return clip;
}

std::vector<uint8_t> encode_wav(const int16_t* samples, size_t frames, uint16_t channels, uint32_t rate) {
    const uint32_t data_bytes = uint32_t(frames * channels * 2);
    std::vector<uint8_t> out;
    out.reserve(44 + data_bytes);
    put_tag(out, "RIFF");
    put_u32(out, 36 + data_bytes);
    put_tag(out, "WAVE");
    put_tag(out, "fmt ");
    put_u32(out, 16);
    put_u16(out, uint16_t(WaveCodec::Pcm));
    put_u16(out, channels);
    put_u32(out, rate);
    put_u32(out, rate * channels * 2);
    put_u16(out, uint16_t(channels * 2));
    put_u16(out, 16);
    put_tag(out, "data");
    put_u32(out, data_bytes);
    // The samples are already little endian, like every machine we build for.
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(samples);
    out.insert(out.end(), bytes, bytes + data_bytes);
    return out;
}

}  // namespace re
