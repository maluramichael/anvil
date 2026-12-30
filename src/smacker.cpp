// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/smacker.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace re {
namespace {

constexpr size_t kHeaderSize = 104;
constexpr uint32_t kMaxSoundChunk = 4u << 20;         // bytes unpacked, over 10 s of 16 bit stereo at 96 kHz
constexpr size_t kMaxTrackSamples = size_t(1) << 26;  // 25 minutes of stereo at 22 kHz

// Bit stream as the MultimediaWiki describes it: byte after byte, in each the lowest bit first. Values of several bits
// are put together from the lowest bit as well.
class BitReader {
public:
    explicit BitReader(ByteView v) : data_(v.data), size_(v.size) {}
    uint32_t bit() {
        if (pos_ / 8 >= size_) throw std::runtime_error("Smacker: bit stream too short");
        const uint32_t b = (uint32_t(data_[pos_ / 8]) >> (pos_ % 8)) & 1u;
        ++pos_;
        return b;
    }
    uint32_t bits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v |= bit() << i;
        return v;
    }

private:
    const uint8_t* data_;
    size_t size_;
    uint64_t pos_ = 0;
};

constexpr int kMaxDepth = 32;  // the description knows no codes over 32 bits, also the guard against endless recursion

struct Node {
    int32_t zero = -1;
    int32_t one = -1;
    int32_t leaf = -1;  // >= 0: a leaf, index into the values
};

// Small tree with leaves of 8 bits. Built by recursion: bit 1 = a branch (first branch 0, then branch 1), bit 0 = a
// leaf with a value of 8 bits. A tree that is not there gives 0 and reads no bits.
struct ByteTree {
    std::vector<Node> nodes;
    std::vector<uint8_t> values;

    int32_t read(BitReader& br, int depth) {
        const int32_t idx = int32_t(nodes.size());
        nodes.push_back({});
        if (br.bit() != 0) {
            if (depth >= kMaxDepth) throw std::runtime_error("Smacker: Huffman tree too deep");
            const int32_t zero = read(br, depth + 1);
            const int32_t one = read(br, depth + 1);
            nodes[idx].zero = zero;
            nodes[idx].one = one;
        } else {
            nodes[idx].leaf = int32_t(values.size());
            values.push_back(uint8_t(br.bits(8)));
        }
        return idx;
    }
    uint8_t get(BitReader& br) const {
        if (nodes.empty()) return 0;
        int32_t n = 0;
        while (nodes[n].leaf < 0) n = br.bit() != 0 ? nodes[n].one : nodes[n].zero;
        return values[nodes[n].leaf];
    }
};

// Head tree with a presence bit and a closing zero bit.
void read_byte_tree(BitReader& br, ByteTree& tree) {
    if (br.bit() == 0) return;
    tree.read(br, 0);
    if (br.bit() != 0) throw std::runtime_error("Smacker: end bit after a small tree is not 0");
}

// Run lengths of the block chains: index 0 to 58 means 1 to 59 blocks, 59 to 63 mean 128, 256, 512, 1024, 2048.
int block_run(uint32_t index) {
    static constexpr int kLong[5] = {128, 256, 512, 1024, 2048};
    return index < 59 ? int(index) + 1 : kLong[index - 59];
}

// Colour of 6 bits to 8 bits: (v << 2) | (v >> 4), the values of the table in the description (0x00, 0x04, ..., 0xff).
uint32_t expand6(uint8_t v) {
    const uint32_t six = v & 0x3fu;
    return (six << 2) | (six >> 4);
}

// The two pixels of a value, the low byte on the left.
void put_pair(uint8_t* out, uint32_t pair) {
    out[0] = uint8_t(pair);
    out[1] = uint8_t(pair >> 8);
}

// SMK4 has two more ways to fill a full block, one choice for the whole chain: after a 1 bit "doubled", after 0 1
// "lines".
enum class FullMode {
    single,   // every pixel on its own, 8 values
    doubled,  // 2 values, each a 2x2 square of one colour on the left and one on the right
    lines     // 4 values, each line is shown twice
};

FullMode read_full_mode(BitReader& br) {
    if (br.bit() != 0) return FullMode::doubled;
    return br.bit() != 0 ? FullMode::lines : FullMode::single;
}

// The blocks of 4x4 pixels, out is the upper left one. A line of a full block takes the value of pixels 2/3 first.
// Codes is the big tree of the decoder.
template <class Codes>
void full_block(uint8_t* out, size_t stride, FullMode mode, Codes& full, BitReader& br) {
    const size_t lines = mode == FullMode::single ? 1 : 2;  // lines that show the same values
    for (size_t y = 0; y < 4; y += lines, out += lines * stride) {
        if (mode == FullMode::doubled) {
            const uint32_t pair = full.get(br);
            out[0] = out[1] = uint8_t(pair);
            out[2] = out[3] = uint8_t(pair >> 8);
        } else {
            put_pair(out + 2, full.get(br));
            put_pair(out, full.get(br));
        }
        if (lines == 2) std::memcpy(out + stride, out, 4);
    }
}

// Two colours (MClr) and a mask of 16 bits (MMap), 4 bits per line, bit set = upper colour.
template <class Codes>
void mono_block(uint8_t* out, size_t stride, Codes& mclr, Codes& mmap, BitReader& br) {
    const uint32_t colours = mclr.get(br);
    uint32_t map = mmap.get(br);
    const uint8_t upper = uint8_t(colours >> 8);
    const uint8_t lower = uint8_t(colours);
    for (int y = 0; y < 4; ++y, out += stride, map >>= 4)
        for (int x = 0; x < 4; ++x) out[x] = ((map >> x) & 1) != 0 ? upper : lower;
}

void fill_block(uint8_t* out, size_t stride, uint8_t colour) {
    for (int y = 0; y < 4; ++y, out += stride) std::memset(out, colour, 4);
}

int16_t from_8_bit(uint8_t v) {
    return int16_t((int(v) - 128) * 256);
}

std::vector<int16_t> convert_raw_chunk(const SmackerAudioTrack& track, ByteView chunk) {
    const size_t channels = track.stereo ? 2 : 1;
    const size_t frames = chunk.size / (channels * (track.is16 ? 2 : 1));
    std::vector<int16_t> out(frames * channels);
    for (size_t i = 0; i < out.size(); ++i) out[i] = track.is16 ? chunk.read<int16_t>(i * 2) : from_8_bit(chunk[i]);
    return out;
}

// Sound of one track in one frame. Packed: number of bytes when unpacked (32 bits), then a bit stream: a bit "there is
// sound", a bit stereo, a bit 16 bit, per channel a small tree (with 16 bits two, low byte and high byte), the first
// value per channel (right before left, high byte before low byte), then the differences to the value before.
std::vector<int16_t> decode_audio_chunk(const SmackerAudioTrack& track, ByteView chunk) {
    if (!track.compressed) return convert_raw_chunk(track, chunk);
    if (chunk.size < 4) throw std::runtime_error("Smacker: packed sound is cut short");
    const uint32_t unpacked = chunk.read<uint32_t>(0);
    BitReader br(chunk.from(4));
    if (br.bit() == 0) return {};
    const bool stereo = br.bit() != 0;
    const bool is16 = br.bit() != 0;
    if (stereo != track.stereo || is16 != track.is16)
        throw std::runtime_error("Smacker: sound block does not match the header");
    // A tree with a single leaf takes no bits per value, so the stream itself sets no limit.
    if (unpacked > kMaxSoundChunk) throw std::runtime_error("Smacker: implausible size of a sound block");

    const size_t channels = stereo ? 2 : 1;
    const size_t width = is16 ? 2 : 1;
    std::array<ByteTree, 4> trees;
    for (size_t i = 0; i < channels * width; ++i) read_byte_tree(br, trees[i]);
    std::array<uint32_t, 2> value{};  // only the low 8 or 16 bits count
    for (size_t c = channels; c-- > 0;) {
        value[c] = br.bits(8);
        if (is16) value[c] = value[c] << 8 | br.bits(8);
    }
    std::vector<int16_t> out(unpacked / (channels * width) * channels);
    for (size_t i = 0; i < out.size(); ++i) {
        const size_t c = i % channels;
        if (i >= channels) {
            value[c] += trees[c * width].get(br);
            if (is16) value[c] += uint32_t(trees[c * width + 1].get(br)) << 8;
        }
        out[i] = is16 ? int16_t(uint16_t(value[c])) : from_8_bit(uint8_t(value[c]));
    }
    return out;
}

}  // namespace

// Big tree with leaves of 16 bits. Head: presence bit, tree of the low bytes, tree of the high bytes, three escape
// values of 16 bits, the structure (leaf = low byte from the first small tree, high byte from the second), a zero bit.
// A leaf whose value equals an escape value stands for one of the three values given last; these start at 0 in every
// frame (the description: "recently used values", FFmpeg resets the places per frame).
struct SmackerDecoder::Tree {
    std::vector<Node> nodes;
    std::vector<uint16_t> values;
    int32_t last[3] = {-1, -1, -1};
    uint32_t escapes[3] = {};

    int32_t read(BitReader& br, const ByteTree& low, const ByteTree& high, int depth) {
        const int32_t idx = int32_t(nodes.size());
        nodes.push_back({});
        if (br.bit() != 0) {
            if (depth >= kMaxDepth) throw std::runtime_error("Smacker: Huffman tree too deep");
            const int32_t zero = read(br, low, high, depth + 1);
            const int32_t one = read(br, low, high, depth + 1);
            nodes[idx].zero = zero;
            nodes[idx].one = one;
        } else {
            // Low byte first, then high byte, in two statements: the order of the operands of | is not fixed in C++.
            uint32_t v = low.get(br);
            v |= uint32_t(high.get(br)) << 8;
            const int32_t slot = int32_t(values.size());
            for (int i = 0; i < 3; ++i) {
                if (v == escapes[i]) {
                    last[i] = slot;
                    v = 0;
                    break;
                }
            }
            nodes[idx].leaf = slot;
            values.push_back(uint16_t(v));
        }
        return idx;
    }

    void read_head(BitReader& br) {
        if (br.bit() == 0) {
            // No tree: one leaf with 0, the three places share one of their own.
            nodes.assign(1, Node{});
            nodes[0].leaf = 0;
            values.assign(2, 0);
            last[0] = last[1] = last[2] = 1;
            return;
        }
        ByteTree low, high;
        read_byte_tree(br, low);
        read_byte_tree(br, high);
        for (uint32_t& escape : escapes) escape = br.bits(16);
        read(br, low, high, 0);
        if (br.bit() != 0) throw std::runtime_error("Smacker: end bit after a big tree is not 0");
        for (int32_t& place : last) {
            if (place < 0) {
                place = int32_t(values.size());
                values.push_back(0);
            }
        }
    }

    void reset() {
        for (const int32_t place : last) values[place] = 0;
    }

    uint16_t get(BitReader& br) {
        int32_t n = 0;
        while (nodes[n].leaf < 0) n = br.bit() != 0 ? nodes[n].one : nodes[n].zero;
        const uint16_t v = values[nodes[n].leaf];
        if (values[last[0]] != v) {
            values[last[2]] = values[last[1]];
            values[last[1]] = values[last[0]];
            values[last[0]] = v;
        }
        return v;
    }
};

double SmackerHeader::frame_ms() const {
    if (frame_rate > 0) return double(frame_rate);
    if (frame_rate < 0) return -double(frame_rate) / 100.0;
    return 100.0;
}

SmackerHeader parse_smacker_header(ByteView film) {
    if (film.size < kHeaderSize) throw std::runtime_error("Smacker: header is cut short");
    ByteReader r(film);
    const std::string signature = r.chars(4);
    SmackerHeader h;
    if (signature == "SMK2")
        h.version = 2;
    else if (signature == "SMK4")
        h.version = 4;
    else
        throw std::runtime_error("Smacker: no SMK2 or SMK4 signature");
    h.width = r.u32();
    h.height = r.u32();
    h.frames = r.u32();
    h.frame_rate = r.i32();
    h.flags = r.u32();
    for (uint32_t& v : h.audio_size) v = r.u32();
    h.trees_size = r.u32();
    for (uint32_t& v : h.table_size) v = r.u32();
    for (uint32_t& v : h.audio_rate) v = r.u32();
    if (h.width == 0 || h.height == 0 || h.width > 4096 || h.height > 4096)
        throw std::runtime_error("Smacker: implausible picture size");
    if (h.frames == 0 || h.frames > 100000) throw std::runtime_error("Smacker: implausible number of frames");
    return h;
}

SmackerDecoder::SmackerDecoder(ByteView film) : film_(film), header_(parse_smacker_header(film)) {
    if (header_.width % 4 != 0 || header_.height % 4 != 0)
        throw std::runtime_error("Smacker: picture size is no multiple of 4");

    const size_t count = header_.frames + (header_.has_ring_frame() ? 1 : 0);
    if (count > (film.size - kHeaderSize) / 5 || header_.trees_size > film.size - kHeaderSize - count * 5)
        throw std::runtime_error("Smacker: tables or trees behind the end of the file");
    ByteReader r(film, kHeaderSize);
    frame_sizes_.resize(count);
    frame_types_.resize(count);
    for (size_t& size : frame_sizes_) size = r.u32() & ~3u;  // the low 2 bits are flags
    for (uint8_t& type : frame_types_) type = r.u8();

    BitReader br(film.sub(r.pos(), header_.trees_size));
    static constexpr const char* kTreeNames[4] = {"MMap", "MClr", "Full", "Type"};
    for (size_t i = 0; i < trees_.size(); ++i) {
        trees_[i] = std::make_unique<Tree>();
        try {
            trees_[i]->read_head(br);
        } catch (const std::runtime_error& e) {
            throw std::runtime_error(std::string(e.what()) + " (tree " + kTreeNames[i] + ")");
        }
    }

    size_t pos = r.pos() + header_.trees_size;
    frame_offsets_.resize(count);
    for (size_t i = 0; i < count; ++i) {
        if (frame_sizes_[i] > film.size - pos)
            throw std::runtime_error("Smacker: frame " + std::to_string(i) + " behind the end of the file");
        frame_offsets_[i] = pos;
        pos += frame_sizes_[i];
    }
    total_size_ = pos;
    pixels_.assign(size_t(header_.width) * header_.height, 0);
}

SmackerDecoder::~SmackerDecoder() = default;

bool SmackerDecoder::next_frame(bool loop) {
    int next = current_ + 1;
    if (next >= frame_count()) {
        if (!loop) return false;
        if (header_.has_ring_frame()) {
            // The ring frame turns the last picture into the first, the film then goes on with frame 1.
            decode_frame(header_.frames);
            current_ = 0;
            ++decoded_;
            return true;
        }
        next = 0;
    }
    decode_frame(size_t(next));
    current_ = next;
    ++decoded_;
    return true;
}

SmackerDecoder::FrameParts SmackerDecoder::split_frame(size_t index) const {
    const ByteView frame = film_.sub(frame_offsets_[index], frame_sizes_[index]);
    const uint8_t type = frame_types_[index];
    FrameParts parts;
    if (frame.empty()) return parts;
    size_t pos = 0;
    if ((type & 1) != 0) {
        const size_t length = size_t(frame[0]) * 4;  // in units of 4 bytes, this byte included
        if (length == 0 || length > frame.size) throw std::runtime_error("Smacker: broken palette block");
        parts.palette = frame.sub(1, length - 1);
        pos = length;
    }
    for (size_t track = 0; track < parts.sound.size(); ++track) {
        if ((type & (2 << track)) == 0) continue;
        if (frame.size - pos < 4) throw std::runtime_error("Smacker: sound block is cut short");
        const uint32_t length = frame.read<uint32_t>(pos);  // these 4 bytes included
        if (length < 4 || length > frame.size - pos) throw std::runtime_error("Smacker: broken sound block");
        parts.sound[track] = frame.sub(pos + 4, length - 4);
        pos += length;
    }
    parts.video = frame.from(pos);
    return parts;
}

void SmackerDecoder::decode_frame(size_t index) {
    const FrameParts parts = split_frame(index);
    decode_palette(parts.palette);
    if (audio_callback_) {
        for (int track = 0; track < 7; ++track) deliver_audio(track, parts.sound[size_t(track)]);
    }
    if (!parts.video.empty()) decode_video(parts.video);  // else the picture before stays
}

SmackerAudioTrack SmackerDecoder::audio_track(int index) const {
    SmackerAudioTrack track;
    if (index < 0 || index > 6) return track;
    const uint32_t bits = header_.audio_rate[index];
    track.rate = bits & 0xffffffu;
    track.present = (bits & 0x40000000u) != 0 && track.rate > 0;
    track.compressed = (bits & 0x80000000u) != 0;
    track.is16 = (bits & 0x20000000u) != 0;
    track.stereo = (bits & 0x10000000u) != 0;
    return track;
}

void SmackerDecoder::deliver_audio(int track, ByteView chunk) const {
    const SmackerAudioTrack format = audio_track(track);
    if (!format.present || chunk.empty()) return;
    const std::vector<int16_t> samples = decode_audio_chunk(format, chunk);
    if (samples.empty()) return;
    PcmBlock block;
    block.track = track;
    block.sample_rate = format.rate;
    block.channels = format.stereo ? 2 : 1;
    block.samples = samples.data();
    block.frames = samples.size() / size_t(block.channels);
    block.start_seconds = double(decoded_) * frame_ms() / 1000.0;
    audio_callback_(block);
}

std::vector<int16_t> SmackerDecoder::decode_audio(int track, int& rate, int& channels) const {
    const SmackerAudioTrack format = audio_track(track);
    rate = int(format.rate);
    channels = format.stereo ? 2 : 1;
    std::vector<int16_t> out;
    if (!format.present) return out;
    for (size_t i = 0; i < header_.frames; ++i) {
        const ByteView chunk = split_frame(i).sound[size_t(track)];
        if (chunk.empty()) continue;
        const std::vector<int16_t> samples = decode_audio_chunk(format, chunk);
        if (samples.size() > kMaxTrackSamples - out.size())
            throw std::runtime_error("Smacker: implausible length of a sound track");
        out.insert(out.end(), samples.begin(), samples.end());
    }
    return out;
}

// Change of the palette (the description): a byte b with bit 7: (b & 0x7f) + 1 entries stay; with bit 6: copy
// (b & 0x3f) + 1 entries of the palette before, from the index in the next byte; else b is red, green and blue follow
// (6 bits each). Copies come from the palette before this change. A block that ends early leaves the rest as it was.
void SmackerDecoder::decode_palette(ByteView chunk) {
    const std::array<uint32_t, 256> before = palette_;
    ByteReader r(chunk);
    size_t entry = 0;
    while (entry < palette_.size() && r.remaining() > 0) {
        const uint8_t b = r.u8();
        if ((b & 0x80) != 0) {
            entry += (b & 0x7fu) + 1;
        } else if ((b & 0x40) != 0) {
            if (r.remaining() < 1) throw std::runtime_error("Smacker: palette block is cut short");
            const size_t count = (b & 0x3fu) + 1;
            const size_t from = r.u8();
            if (from + count > before.size()) throw std::runtime_error("Smacker: palette copy past entry 255");
            for (size_t i = 0; i < count && entry < palette_.size(); ++i, ++entry) palette_[entry] = before[from + i];
        } else {
            if (r.remaining() < 2) throw std::runtime_error("Smacker: palette block is cut short");
            const uint32_t red = expand6(b);
            const uint32_t green = expand6(r.u8());
            const uint32_t blue = expand6(r.u8());
            palette_[entry++] = red << 16 | green << 8 | blue;
        }
    }
}

// Video bit stream (the description): blocks of 4x4 pixels, row by row. The Type tree gives per chain: bits 0-1 the
// kind, bits 2-7 the run length, bits 8-15 the fill colour. Kinds: 0 mono, 1 full, 2 skip (the block stays from the
// frame before), 3 fill.
void SmackerDecoder::decode_video(ByteView data) {
    for (const std::unique_ptr<Tree>& tree : trees_) tree->reset();
    Tree& mmap = *trees_[0];
    Tree& mclr = *trees_[1];
    Tree& full = *trees_[2];
    Tree& types = *trees_[3];
    BitReader br(data);
    const size_t stride = header_.width;
    const size_t per_row = stride / 4;
    const size_t blocks = per_row * (header_.height / 4);
    size_t block = 0;
    while (block < blocks) {
        const uint32_t type = types.get(br);
        const uint32_t kind = type & 3;
        const FullMode mode = kind == 1 && header_.version == 4 ? read_full_mode(br) : FullMode::single;
        for (int run = block_run((type >> 2) & 0x3f); run > 0 && block < blocks; --run, ++block) {
            uint8_t* out = pixels_.data() + block / per_row * 4 * stride + block % per_row * 4;
            if (kind == 0)
                mono_block(out, stride, mclr, mmap, br);
            else if (kind == 1)
                full_block(out, stride, mode, full, br);
            else if (kind == 3)
                fill_block(out, stride, uint8_t(type >> 8));
        }
    }
}

std::vector<size_t> find_smacker_movies(ByteView file) {
    std::vector<size_t> found;
    size_t pos = 0;
    while (pos < file.size && file.size - pos >= kHeaderSize) {
        const ByteView rest = file.from(pos);
        if (std::memcmp(rest.data, "SMK2", 4) != 0 && std::memcmp(rest.data, "SMK4", 4) != 0) {
            ++pos;
            continue;
        }
        try {
            const SmackerDecoder film(rest);
            found.push_back(pos);
            pos += film.total_size();
        } catch (const std::exception&) {
            pos += 4;  // the signature by chance, or a broken film
        }
    }
    return found;
}

}  // namespace re
