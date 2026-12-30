// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The picture of Smacker films ("SMK2" and "SMK4", .smk), frame by frame. The sound blocks are skipped.
// The format is taken from the public description "Smacker" in the MultimediaWiki (wiki.multimedia.cx). To settle
// single points (escape values of the big trees, reset per frame, order of the pixels in a full block) the LGPL decoder
// in FFmpeg (libavcodec/smacker.c) was read, nothing was taken over.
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
#include <memory>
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
    void rewind() { current_ = -1; }

    // width() x height() bytes, one palette index each, rows from the top.
    const uint8_t* pixels() const { return pixels_.data(); }
    // 256 entries 0x00RRGGBB.
    const uint32_t* palette() const { return palette_.data(); }

private:
    struct Tree;

    void decode_frame(size_t index);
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
};

}  // namespace re
