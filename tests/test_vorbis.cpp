// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Ogg Vorbis, with two files we made ourselves: tests/data/tone.ogg (0.5 s of 440 Hz, mono, 22050 Hz) and
// tests/data/film.ogv (1 s of Theora test picture with 440 Hz left and 880 Hz right, 44100 Hz).
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "re/test.h"
#include "re/vorbis.h"

using re::test::check;

namespace {

using Data = std::vector<uint8_t>;

Data load(const std::string& name) {
    std::ifstream in(std::string(ANVIL_TEST_DATA) + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

re::ByteView view(const Data& d) {
    return {d.data(), d.size()};
}

bool refused(const Data& d) {
    try {
        const re::VorbisDecoder decoder(view(d));
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

// Upward passes through zero of one channel: the frequency times the length.
int waves(const re::SoundClip& clip, size_t channel) {
    int n = 0;
    for (size_t i = 1; i < clip.frames(); ++i) {
        const int before = clip.samples[(i - 1) * clip.channels + channel];
        const int now = clip.samples[i * clip.channels + channel];
        if (before < 0 && now >= 0) ++n;
    }
    return n;
}

// Checksum of an Ogg page (RFC 3533): polynomial 0x04c11db7, no reflection, its own field counts as 0.
uint32_t page_checksum(const uint8_t* page, size_t size) {
    uint32_t crc = 0;
    for (size_t i = 0; i < size; ++i) {
        crc ^= uint32_t(i >= 22 && i < 26 ? 0 : page[i]) << 24;
        for (int bit = 0; bit < 8; ++bit) crc = (crc << 1) ^ ((crc & 0x80000000u) != 0 ? 0x04c11db7u : 0);
    }
    return crc;
}

// The file with another length: the position in its last page.
Data with_length(Data d, uint64_t frames) {
    const char mark[] = {'O', 'g', 'g', 'S'};
    const size_t last = size_t(std::find_end(d.begin(), d.end(), std::begin(mark), std::end(mark)) - d.begin());
    std::memcpy(&d[last + 6], &frames, sizeof(frames));
    const uint32_t checksum = page_checksum(&d[last], d.size() - last);
    std::memcpy(&d[last + 22], &checksum, sizeof(checksum));
    return d;
}

void check_seek(const std::string& name) {
    const Data file = load(name);
    const auto whole = re::decode_vorbis(view(file));
    re::VorbisDecoder decoder(view(file));
    const uint32_t frames = decoder.frames();
    std::vector<int16_t> part(size_t(700) * decoder.channels());
    uint32_t at = 1;
    for (int i = 0; i < 200; ++i) {
        at = (at * 7919u + 13u) % frames;
        decoder.seek(at);
        const size_t want = std::min<size_t>(700, frames - at);
        const bool right = decoder.position() == at && decoder.read(part.data(), 700) == want &&
                           std::equal(part.begin(), part.begin() + std::ptrdiff_t(want * decoder.channels()),
                                      whole->samples.begin() + std::ptrdiff_t(size_t(at) * decoder.channels()));
        check(right, name + ": the same sound after a jump to " + std::to_string(at));
    }
    decoder.seek(frames + 5);
    check(decoder.ended() && decoder.position() == frames && decoder.read(part.data(), 1) == 0,
          name + ": past the end");
    decoder.rewind();
    check(!decoder.ended() && decoder.read(part.data(), 700) == 700 &&
              std::equal(part.begin(), part.end(), whole->samples.begin()),
          name + ": from the start again");
}

}  // namespace

RE_TEST(vorbis_decodes_a_tone) {
    const Data file = load("tone.ogg");
    check(re::is_ogg(view(file)) && !re::is_ogg({file.data(), 3}), "an Ogg file by its first bytes");
    re::VorbisDecoder decoder(view(file));
    check(decoder.channels() == 1 && decoder.rate() == 22050 && decoder.frames() == 11025, "mono, 22050 Hz, 0.5 s");

    const auto clip = re::decode_vorbis(view(file));
    check(clip->rate == 22050 && clip->channels == 1 && clip->frames() == 11025, "the clip has the whole length");
    check(std::abs(waves(*clip, 0) - 220) <= 1, "440 Hz");

    std::vector<int16_t> pieces, part(997);
    for (size_t size = 1; !decoder.ended(); size = size * 3 % 997 + 1) {
        const size_t got = decoder.read(part.data(), size);
        pieces.insert(pieces.end(), part.begin(), part.begin() + std::ptrdiff_t(got));
    }
    check(pieces == clip->samples, "pieces of any size give the same sound");
    check(decoder.ended() && decoder.position() == 11025, "the end");
}

RE_TEST(vorbis_sound_of_a_film) {
    const auto clip = re::decode_vorbis(view(load("film.ogv")));
    check(clip->rate == 44100 && clip->channels == 2 && clip->frames() == 44100, "stereo, 44100 Hz, 1 s");
    check(std::abs(waves(*clip, 0) - 440) <= 1 && std::abs(waves(*clip, 1) - 880) <= 1, "440 Hz left, 880 Hz right");
}

RE_TEST(vorbis_seek) {
    check_seek("tone.ogg");
    check_seek("film.ogv");
}

RE_TEST(vorbis_loops_in_the_mixer) {
    const Data file = load("tone.ogg");
    re::MixerConfig config;
    config.rate = 22050;
    re::SoundParams loop;
    loop.loop = true;
    re::Mixer streamed(config), whole(config);
    const re::SoundHandle voice = streamed.play(std::make_shared<re::VorbisStream>(file), loop);
    whole.play(re::decode_vorbis(view(file)), loop);
    std::vector<int16_t> a(size_t(2) * 30000), b(a.size());
    streamed.render(a.data(), 30000);
    whole.render(b.data(), 30000);
    check(a == b, "a stream in a loop sounds like the clip");
    check(streamed.playing(voice), "the loop goes on");
}

RE_TEST(vorbis_refuses_and_survives_broken_files) {
    const Data tone = load("tone.ogg"), film = load("film.ogv");
    check(refused({}) && refused(Data(5000, 0x55)) && refused({'O', 'g', 'g', 'S'}), "no Ogg file");
    check(refused(Data(tone.begin(), tone.begin() + 200)), "only the start of the head");
    check(!refused(with_length(tone, 11025)) && refused(with_length(tone, uint64_t(1) << 31)) &&
              refused(with_length(tone, uint64_t(1) << 40)),
          "a length that the file cannot have");
    check(re::decode_vorbis(view(with_length(tone, 1000000)))->frames() < 20000, "a clip holds only what was decoded");

    // No outcome is fixed here: nothing but an exception may happen (the CI runs this with sanitizers).
    uint32_t random = 1;
    const auto next = [&random] { return (random = random * 1664525u + 1013904223u) >> 8; };
    int played = 0, refusals = 0;
    for (int i = 0; i < 400; ++i) {
        Data d = i % 2 == 0 ? tone : film;
        if (i % 4 < 2) d.resize(next() % d.size());
        for (uint32_t n = d.empty() ? 0 : next() % 8; n > 0; --n) d[next() % d.size()] = uint8_t(next());
        try {
            re::VorbisDecoder decoder(view(d));
            std::vector<int16_t> part(size_t(2048) * decoder.channels());
            for (int k = 0; k < 6; ++k) {
                decoder.seek(next() % (decoder.frames() + 1));
                decoder.read(part.data(), 2048);
            }
            decoder.rewind();
            while (decoder.read(part.data(), 2048) > 0) {
            }
            check(decoder.ended(), "a damaged file comes to its end");
            ++played;
        } catch (const std::runtime_error&) {
            ++refusals;
        }
    }
    check(played > 0 && refusals > 0, "some damaged files still play, some are refused");
}
