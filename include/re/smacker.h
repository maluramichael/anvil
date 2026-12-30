// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Smacker films ("SMK2" and "SMK4", .smk): the picture frame by frame, the sound as 16 bit PCM.
// The format is taken from the public description "Smacker" in the MultimediaWiki (wiki.multimedia.cx). To settle
// single points (escape values of the big trees, reset per frame, order of the pixels in a full block, order of the
// first sound values) the LGPL decoder in FFmpeg (libavcodec/smacker.c) was read, nothing was taken over.
//
// File (little endian):
//   header, 104 bytes  "SMK2"/"SMK4", width, height, frames, frame rate, flags, 7 x sound size, size of the trees,
//                      4 x table size (MMap, MClr, Full, Type), 7 x sound rate, 1 x unused
//   frame sizes        (frames + ring frame) x u32, the low 2 bits are flags (bit 0 key frame)
//   frame types        (frames + ring frame) x u8: bit 0 palette, bits 1 to 7 sound tracks 0 to 6
//   trees              a bit stream with the four big Huffman trees
//   frames             each: [palette] [sound tracks] video bit stream
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "re/bytes.h"

namespace re {

struct SmackerHeader {
    uint32_t version = 2;  // 2 ("SMK2") or 4 ("SMK4")
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t frames = 0;     // without the ring frame
    int32_t frame_rate = 0;  // > 0: ms per frame, < 0: -1/100 ms per frame, 0: 10 frames/s
    uint32_t flags = 0;      // bit 0 ring frame, bit 1 interlaced, bit 2 doubled in height
    uint32_t audio_size[7] = {};
    uint32_t trees_size = 0;
    uint32_t table_size[4] = {};  // MMap, MClr, Full, Type (memory the trees take in the original)
    uint32_t audio_rate[7] = {};  // bit 31 packed, 30 present, 29 16 bit, 28 stereo, 27/26 Bink, rest Hz

    bool has_ring_frame() const { return (flags & 1) != 0; }
    // Milliseconds per frame by the rule above.
    double frame_ms() const;
};

// Throws std::runtime_error when this is no Smacker header or its sizes make no sense.
SmackerHeader parse_smacker_header(ByteView film);

struct SmackerAudioTrack {
    bool present = false;  // the header names the track and a rate above 0
    bool compressed = false, is16 = false, stereo = false;
    uint32_t rate = 0;  // Hz
};

// Sound of one track in one frame: 16 bit, stereo as left, right, left, ... Valid only during the call.
struct PcmBlock {
    int track = 0;             // 0 to 6
    uint32_t sample_rate = 0;  // Hz
    int channels = 1;
    const int16_t* samples = nullptr;  // frames x channels values
    size_t frames = 0;
    double start_seconds = 0;  // when the picture of the same frame is due, see set_audio_callback
};
using PcmCallback = std::function<void(const PcmBlock&)>;

// Decodes a film frame by frame. next_frame() decodes the next one into pixels() and palette(). With loop a film with a
// ring frame (the difference from the last to the first frame) goes on from the start without decoding it anew, one
// without jumps back and decodes frame 0 again.
class SmackerDecoder {
public:
    // Reads the header, the tables and the trees. The bytes of the view have to outlive the decoder. Throws
    // std::runtime_error on broken data, also when a frame lies behind the end of the view.
    explicit SmackerDecoder(ByteView film);
    ~SmackerDecoder();

    const SmackerHeader& header() const { return header_; }
    int width() const { return int(header_.width); }
    int height() const { return int(header_.height); }  // as stored, the size of pixels()
    // Flag bit 2 (doubled): every line is to be shown twice.
    int display_height() const { return (header_.flags & 4) != 0 ? height() * 2 : height(); }
    int frame_count() const { return int(header_.frames); }
    double frame_ms() const { return header_.frame_ms(); }
    // Bytes of the whole film by its header and frame sizes, at most the size of the view. For films that follow each
    // other in one file.
    size_t total_size() const { return total_size_; }

    // Decodes the next frame. false at the end when loop is off. Throws std::runtime_error on broken data.
    bool next_frame(bool loop = false);
    // Number of the frame in pixels() (0 to frame_count()-1), -1 before the first.
    int current_frame() const { return current_; }
    void rewind() {
        current_ = -1;
        decoded_ = 0;
    }

    // width() x height() bytes, one palette index each, rows from the top.
    const uint8_t* pixels() const { return pixels_.data(); }
    // 256 entries 0x00RRGGBB.
    const uint32_t* palette() const { return palette_.data(); }

    // Track 0 to 6; for every other number a track that is not present.
    SmackerAudioTrack audio_track(int index) const;
    // next_frame() then hands over the sound of every track in the frame. Without a callback the sound is not decoded
    // at all. The blocks of a track follow each other without a gap. Films carry their sound ahead of the picture (the
    // first block is longer than its frame), so play them one after the other. start_seconds is the time of the frames
    // decoded since the start or rewind(), it goes on when the film loops.
    void set_audio_callback(PcmCallback callback) { audio_callback_ = std::move(callback); }
    // The whole track at once, independent of next_frame() and without the ring frame. Empty when the track is not
    // present. Throws std::runtime_error on broken data.
    std::vector<int16_t> decode_audio(int track, int& rate, int& channels) const;

private:
    struct Tree;
    // The parts of a frame. What the frame does not have is empty.
    struct FrameParts {
        ByteView palette;
        std::array<ByteView, 7> sound;  // without the length field
        ByteView video;
    };

    FrameParts split_frame(size_t index) const;
    void decode_frame(size_t index);
    void deliver_audio(int track, ByteView chunk) const;
    void decode_palette(ByteView chunk);
    void decode_video(ByteView data);

    ByteView film_;
    SmackerHeader header_;
    std::vector<size_t> frame_offsets_;
    std::vector<size_t> frame_sizes_;
    std::vector<uint8_t> frame_types_;
    std::array<std::unique_ptr<Tree>, 4> trees_;  // MMap, MClr, Full, Type
    std::vector<uint8_t> pixels_;
    std::array<uint32_t, 256> palette_{};
    size_t total_size_ = 0;
    int current_ = -1;
    uint64_t decoded_ = 0;  // frames since the start or rewind()
    PcmCallback audio_callback_;
};

// Offsets of the films that follow each other in one file, also with other data between them. A film that
// SmackerDecoder refuses is left out.
std::vector<size_t> find_smacker_movies(ByteView file);

}  // namespace re
