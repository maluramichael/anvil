// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Ogg Vorbis (.ogg) without a codec of the system (stb_vorbis, also on Windows XP): piece by piece with exact seeking,
// as a stream for the mixer or a whole sound at once. An Ogg film (.ogv) works too: the first Vorbis stream of the file
// is its sound, everything else in it is skipped. Link anvil::vorbis.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "re/bytes.h"
#include "re/file.h"
#include "re/mixer.h"

namespace re {

// Starts like an Ogg file. For a game whose sounds are WAV or Ogg.
bool is_ogg(ByteView file);

// Streaming decoder to interleaved 16 bit (L R L R), mono or stereo, 1000 to 192000 Hz.
class VorbisDecoder {
public:
    // Throws std::runtime_error if there is no such sound in it. The bytes have to outlive the decoder.
    explicit VorbisDecoder(ByteView file);
    ~VorbisDecoder();
    VorbisDecoder(const VorbisDecoder&) = delete;
    VorbisDecoder& operator=(const VorbisDecoder&) = delete;

    uint16_t channels() const;
    uint32_t rate() const;  // samples per second
    // Length as the last page of the file says. A file damaged in the middle can end before that.
    uint32_t frames() const;
    uint32_t position() const;
    // true: read() gives nothing more (until seek).
    bool ended() const;

    // Writes up to `frames` frames to out and returns their number, fewer only at the end.
    size_t read(int16_t* out, size_t frames);
    // Jumps to a frame, past the end means the end.
    void seek(uint32_t frame);
    void rewind() { seek(0); }

private:
    struct State;
    std::unique_ptr<State> state_;
};

// An Ogg Vorbis file that is decoded while it plays, the counterpart of WaveStream. Owns the bytes: a mapped file or a
// copy. Throws like VorbisDecoder.
class VorbisStream : public PcmSource {
public:
    explicit VorbisStream(std::shared_ptr<const MappedFile> file);
    explicit VorbisStream(std::vector<uint8_t> bytes);

    // For seek() and frames(). Not while the stream plays.
    VorbisDecoder& decoder() { return decoder_; }

    uint32_t rate() const override { return decoder_.rate(); }
    uint16_t channels() const override { return decoder_.channels(); }
    size_t read(int16_t* out, size_t frames) override { return decoder_.read(out, frames); }
    bool ended() const override { return decoder_.ended(); }
    bool rewind() override {
        decoder_.rewind();
        return true;
    }

private:
    std::shared_ptr<const MappedFile> file_;
    std::vector<uint8_t> bytes_;
    VorbisDecoder decoder_;  // reads from file_ or bytes_
};

// Reads and decodes a whole file, the counterpart of decode_wave.
std::shared_ptr<const SoundClip> decode_vorbis(ByteView file);

}  // namespace re
