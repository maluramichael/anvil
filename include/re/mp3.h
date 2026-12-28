// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// MP3 without a codec of the system (dr_mp3, also on Windows XP): decoding while it plays, title and artist from the
// ID3 tags. Works on bytes in memory, a mapped file for example. Link anvil::mp3.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace re {

// Decodes to 16 bit stereo, mono goes to both sides. Damaged stretches are skipped.
class Mp3Decoder {
public:
    // nullptr if there is no MP3 sound near the start (after the tags). data has to outlive the decoder.
    static std::unique_ptr<Mp3Decoder> open(const uint8_t* data, size_t size);
    ~Mp3Decoder();
    Mp3Decoder(const Mp3Decoder&) = delete;
    Mp3Decoder& operator=(const Mp3Decoder&) = delete;

    // Samples per second of what the last pull gave (before the first one: of what it will give). A file glued together
    // from several songs can change it on the way: pull stops there, and the next one goes on with the new rate.
    uint32_t rate() const;
    // Up to `frames` pairs of left and right. 0: the end.
    size_t pull(int16_t* out, size_t frames);

private:
    struct State;
    explicit Mp3Decoder(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

struct Mp3Tags {
    std::string title, artist;  // UTF-8, empty if the file does not say
};

// ID3v2.2 to 2.4 at the start, what is missing there from ID3v1 at the end. Never throws because of broken tags.
Mp3Tags read_mp3_tags(const uint8_t* data, size_t size);

}  // namespace re
