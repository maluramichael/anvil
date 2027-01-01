// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "re/mpeg1.h"
#include "re/test.h"

namespace {

using re::test::check;
using Bytes = std::vector<uint8_t>;

Bytes clip() {
    std::ifstream input(std::string(ANVIL_TEST_DATA) + "/mpeg1-test.mpg", std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

bool rejected(re::ByteView bytes) {
    try {
        re::Mpeg1Decoder decoder(bytes);
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

}  // namespace

RE_TEST(mpeg1_pulls_picture_and_pcm_on_one_timeline) {
    const auto film = clip();
    re::Mpeg1Decoder decoder({film.data(), film.size()});
    check(decoder.width() == 64 && decoder.height() == 48 && decoder.frame_rate() == 25, "video metadata");
    check(decoder.sample_rate() == 44100, "audio metadata");

    re::Mpeg1Picture picture;
    re::Mpeg1Pcm pcm;
    const auto read_audio = [&] { return decoder.next_audio(pcm); };
    check(read_audio(), "PCM can be read before a picture");
    if (!pcm.samples) return;
    check(pcm.frames == 1152 && std::abs(pcm.start_seconds - 0.069089) < 0.000002, "first PCM frame and PES delay");
    const auto first_pcm = pcm.samples[0];

    size_t frames = 0;
    Bytes first_picture;
    while (decoder.next_frame(picture)) {
        const auto* rgba = picture.rgba;
        check(rgba[3] == 255 && picture.stride == 256, "opaque RGBA");
        check(std::abs(picture.start_seconds - frames / 25.0) < 0.000001, "picture clock");
        if (frames == 0) first_picture.assign(rgba, rgba + picture.stride * decoder.height());
        ++frames;
    }
    check(frames == 10 && !decoder.next_frame(picture), "all B pictures and the final reference, stable EOF");
    check(pcm.samples[0] == first_pcm, "video pull leaves the audio view valid");

    size_t blocks = 1;
    int peak = 0;
    while (read_audio()) {
        check(std::abs(pcm.start_seconds - (0.069088889 + blocks * 1152.0 / 44100)) < 0.000002, "sample clock");
        for (size_t i = 0; i < pcm.frames; ++i) {
            check(pcm.samples[2 * i] == pcm.samples[2 * i + 1], "mono is duplicated");
            peak = std::max(peak, std::abs(static_cast<int>(pcm.samples[2 * i])));
        }
        ++blocks;
    }
    check(blocks == 13 && peak > 1000 && !read_audio(), "all PCM blocks, nonzero signal, stable EOF");

    decoder.rewind();
    const bool rewound = decoder.next_frame(picture);
    check(rewound && !first_picture.empty() && std::equal(first_picture.begin(), first_picture.end(), picture.rgba),
          "rewind decodes the original first picture again");
    check(read_audio() && pcm.samples[0] == first_pcm, "rewind resets audio too");
}

RE_TEST(mpeg1_refuses_bad_tracks_and_sizes) {
    const auto film = clip();
    check(rejected({}) && rejected({film.data(), 16}) && rejected({film.data(), film.size() - 1}),
          "empty or cut program stream");
    check(rejected({film.data(), 64 * 1024 * 1024 + 1}), "reject over the size limit before reading");
    const auto mutate = [&](std::array<uint8_t, 4> marker, size_t offset, uint8_t value) {
        Bytes broken = film;
        auto found = std::search(broken.begin(), broken.end(), marker.begin(), marker.end());
        check(static_cast<size_t>(broken.end() - found) > offset, "mutation marker in fixture");
        if (static_cast<size_t>(broken.end() - found) <= offset) return false;
        found[offset] = value;
        return rejected({broken.data(), broken.size()});
    };
    check(mutate({0, 0, 1, 0xe0}, 4, 0xff), "PES size larger than input");
    check(mutate({0, 0, 1, 0xb3}, 7, 0x10), "zero frame rate");
    check(mutate({0, 0, 1, 0xb3}, 3, 0xb5), "MPEG-2 extension");
    check(mutate({0, 0, 1, 0xba}, 4, 0x44), "MPEG-2 pack");
}
