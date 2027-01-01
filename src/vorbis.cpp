// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/vorbis.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <stdexcept>
#include <string>

// stb_vorbis checks with assert what a broken file can get wrong while seeking. That must not end the game, seek()
// below handles it.
#if !defined(NDEBUG)
#define NDEBUG
#endif
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "stb_vorbis.c"  // NOLINT(bugprone-suspicious-include): a library in one file
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace re {
namespace {

// Ogg page (RFC 3533, section 6): "OggS", u8 version 0, u8 flags, u64 position, u32 serial number of the stream, u32
// page number, u32 checksum, u8 number of segments, then the size of each segment, then their bytes.
constexpr char kPageMark[] = {'O', 'g', 'g', 'S'};
constexpr size_t kPageHead = 27, kSerialAt = 14, kSegmentsAt = 26;
// First packet of a Vorbis stream (Vorbis I specification, section 4.2.1).
constexpr char kVorbisMark[] = {1, 'v', 'o', 'r', 'b', 'i', 's'};

// The decoder gets a block of memory that grows until the file fits, so a broken file cannot ask for more than this.
constexpr size_t kFirstMemory = 256 * 1024, kMostMemory = 16 * 1024 * 1024;
// A packet has at least one byte and gives at most half of the largest block.
constexpr uint64_t kMostFramesPerByte = 4096;

// Size of the page at the start of `bytes`, 0 if there is no whole page.
size_t page_size(ByteView bytes) {
    if (bytes.size < kPageHead || std::memcmp(bytes.data, kPageMark, sizeof(kPageMark)) != 0 || bytes.data[4] != 0)
        return 0;
    const size_t segments = bytes.data[kSegmentsAt];
    if (bytes.size - kPageHead < segments) return 0;
    size_t size = kPageHead + segments;
    for (size_t i = 0; i < segments; ++i) size += bytes.data[kPageHead + i];
    return size <= bytes.size ? size : 0;
}

bool starts_vorbis(ByteView page) {
    const ByteView packet = page.from(kPageHead + page.data[kSegmentsAt]);
    return packet.size >= sizeof(kVorbisMark) && std::memcmp(packet.data, kVorbisMark, sizeof(kVorbisMark)) == 0;
}

// The pages of the first Vorbis stream. stb_vorbis knows only files with one stream. Without other streams this is a
// part of `file`, otherwise `copy` holds the pages.
ByteView vorbis_pages(ByteView file, std::vector<uint8_t>& copy) {
    std::vector<ByteView> parts;  // pages that follow each other are one part
    uint32_t serial = 0;
    size_t at = 0;
    while (at < file.size) {
        const size_t size = page_size(file.from(at));
        if (size == 0) {
            at = size_t(std::search(file.begin() + at + 1, file.end(), std::begin(kPageMark), std::end(kPageMark)) -
                        file.begin());
            continue;
        }
        const ByteView page = file.sub(at, size);
        const uint32_t page_serial = page.read<uint32_t>(kSerialAt);
        if (parts.empty() ? starts_vorbis(page) : page_serial == serial) {
            serial = page_serial;
            if (!parts.empty() && parts.back().end() == page.begin())
                parts.back().size += size;
            else
                parts.push_back(page);
        }
        at += size;
    }
    if (parts.empty()) throw std::runtime_error("Ogg: no Vorbis sound");
    if (parts.size() == 1) return parts.front();
    for (const ByteView& part : parts) copy.insert(copy.end(), part.begin(), part.end());
    return {copy.data(), copy.size()};
}

// Same rounding as the 16 bit functions of stb_vorbis.
int16_t to_sample(float value) {
    const float v = std::max(-1.0f, std::min(value, 1.0f)) * 32767.0f;
    return int16_t(v + (v > 0.0f ? 0.5f : -0.5f));
}

}  // namespace

struct VorbisDecoder::State {
    std::vector<uint8_t> copy;  // see vorbis_pages
    std::vector<char> memory;   // everything stb_vorbis allocates
    stb_vorbis* vorbis = nullptr;
    uint16_t channels = 0;
    uint32_t rate = 0, frames = 0, position = 0;
    bool broken = false;  // no more sound can be decoded from here

    float** block = nullptr;  // the decoded block, owned by vorbis
    size_t block_frames = 0, block_used = 0;

    State() = default;
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    ~State() {
        if (vorbis) stb_vorbis_close(vorbis);
    }

    void open(ByteView pages) {
        if (pages.size > size_t(INT_MAX)) throw std::runtime_error("Ogg: file too large");
        int error = VORBIS_outofmem;
        for (size_t size = kFirstMemory; !vorbis && error == VORBIS_outofmem && size <= kMostMemory; size *= 2) {
            memory.assign(size, 0);
            const stb_vorbis_alloc block_of_memory = {memory.data(), int(size)};
            vorbis = stb_vorbis_open_memory(pages.data, int(pages.size), &error, &block_of_memory);
        }
        if (!vorbis) throw std::runtime_error("Ogg: broken Vorbis sound (error " + std::to_string(error) + ")");
    }

    bool decode_block() {
        int count = 0;
        block_used = 0;
        const int got = stb_vorbis_get_frame_float(vorbis, &count, &block);
        block_frames = got > 0 ? size_t(got) : 0;
        return block_frames > 0;
    }

    void start() {
        stb_vorbis_seek_start(vorbis);
        block_frames = block_used = 0;
        position = 0;
        broken = false;
    }

    // Goes on by up to `count` frames, into out if there is one.
    size_t advance(int16_t* out, size_t count) {
        count = std::min(count, size_t(frames - position));
        size_t done = 0;
        while (done < count && !broken) {
            if (block_used == block_frames && !decode_block()) {
                broken = true;
                break;
            }
            const size_t n = std::min(count - done, block_frames - block_used);
            if (out) copy_block(out + done * channels, n);
            block_used += n;
            done += n;
        }
        position += uint32_t(done);
        return done;
    }

    void copy_block(int16_t* out, size_t count) const {
        for (size_t c = 0; c < channels; ++c) {
            const float* const in = block[c] + block_used;
            for (size_t i = 0; i < count; ++i) out[i * channels + c] = to_sample(in[i]);
        }
    }

    // Lets stb_vorbis find the block with the frame. Its own stb_vorbis_seek trusts that the block can be decoded.
    bool jump(uint32_t frame) {
        if (!stb_vorbis_seek_frame(vorbis, frame)) return false;
        const int64_t block_start = vorbis->current_loc;
        if (block_start < 0 || block_start > int64_t(frame) || !decode_block()) return false;
        const uint64_t skip = uint64_t(int64_t(frame) - block_start);
        if (skip >= block_frames) return false;
        block_used = size_t(skip);
        position = frame;
        broken = false;
        return true;
    }
};

bool is_ogg(ByteView file) {
    return file.size >= sizeof(kPageMark) && std::memcmp(file.data, kPageMark, sizeof(kPageMark)) == 0;
}

VorbisDecoder::VorbisDecoder(ByteView file) : state_(std::make_unique<State>()) {
    State& s = *state_;
    const ByteView pages = vorbis_pages(file, s.copy);
    s.open(pages);
    const stb_vorbis_info info = stb_vorbis_get_info(s.vorbis);
    if (info.channels < 1 || info.channels > 2 || info.sample_rate < 1000 || info.sample_rate > 192000)
        throw std::runtime_error("Ogg: " + std::to_string(info.channels) + " channels with " +
                                 std::to_string(info.sample_rate) + " Hz");
    const int64_t frames = stb_vorbis_stream_length_in_samples64(s.vorbis);
    if (frames < 0 || frames > int64_t(UINT32_MAX) || uint64_t(frames) > pages.size * kMostFramesPerByte)
        throw std::runtime_error("Ogg: impossible length");
    s.channels = uint16_t(info.channels);
    s.rate = info.sample_rate;
    s.frames = uint32_t(frames);
}

VorbisDecoder::~VorbisDecoder() = default;

uint16_t VorbisDecoder::channels() const {
    return state_->channels;
}

uint32_t VorbisDecoder::rate() const {
    return state_->rate;
}

uint32_t VorbisDecoder::frames() const {
    return state_->frames;
}

uint32_t VorbisDecoder::position() const {
    return state_->position;
}

bool VorbisDecoder::ended() const {
    return state_->broken || state_->position >= state_->frames;
}

size_t VorbisDecoder::read(int16_t* out, size_t frames) {
    return state_->advance(out, frames);
}

void VorbisDecoder::seek(uint32_t frame) {
    State& s = *state_;
    frame = std::min(frame, s.frames);
    if (frame == s.position && !s.broken) return;
    if (frame == s.frames) {
        s.position = frame;
        return;
    }
    if (frame > 0 && s.jump(frame)) return;
    // The start, or a damaged file without a way to jump there: decode up to the frame.
    s.start();
    s.advance(nullptr, frame);
}

VorbisStream::VorbisStream(std::shared_ptr<const MappedFile> file) : file_(std::move(file)), decoder_(file_->view()) {}

VorbisStream::VorbisStream(std::vector<uint8_t> bytes)
    : bytes_(std::move(bytes)), decoder_({bytes_.data(), bytes_.size()}) {}

std::shared_ptr<const SoundClip> decode_vorbis(ByteView file) {
    VorbisDecoder decoder(file);
    auto clip = std::make_shared<SoundClip>();
    clip->rate = decoder.rate();
    clip->channels = decoder.channels();
    // Not sized by frames(): that number comes from the file.
    std::vector<int16_t> part(size_t(4096) * clip->channels);
    while (const size_t got = decoder.read(part.data(), 4096))
        clip->samples.insert(clip->samples.end(), part.data(), part.data() + got * clip->channels);
    return clip;
}

}  // namespace re
