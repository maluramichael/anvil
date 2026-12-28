// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// MP3: sound of a tone we made ourselves (tests/data/tone.mp3, 0.5 s of 440 Hz, mono, 44100 Hz) and the tags.
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "re/mp3.h"
#include "re/test.h"

using re::test::check;

namespace {

using Data = std::vector<uint8_t>;

std::string tone() {
    std::ifstream in(std::string(ANVIL_TEST_DATA) + "/tone.mp3", std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::unique_ptr<re::Mp3Decoder> open(const std::string& s) {
    return re::Mp3Decoder::open(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

re::Mp3Tags tags(const std::string& s) {
    return re::read_mp3_tags(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

std::string size_bytes(size_t n, int bits, int count = 4) {
    std::string out;
    for (int i = count - 1; i >= 0; --i) out += static_cast<char>((n >> (i * bits)) & ((1u << bits) - 1));
    return out;
}

std::string frame(int version, const std::string& id, const std::string& content, char format = 0) {
    if (version == 2) return id + size_bytes(content.size(), 8, 3) + content;
    return id + size_bytes(content.size(), version == 4 ? 7 : 8) + std::string(1, '\0') + format + content;
}

std::string tag(int version, const std::string& frames, char flags = 0) {
    return "ID3" + std::string(1, static_cast<char>(version)) + '\0' + flags + size_bytes(frames.size(), 7) + frames;
}

std::string padded(std::string s, size_t n) {
    s.resize(n, '\0');
    return s;
}

std::string id3v1(const std::string& title, const std::string& artist) {
    return padded("TAG" + padded(title, 30) + padded(artist, 30), 128);
}

struct Sound {
    std::vector<int16_t> samples;
    std::vector<uint32_t> rates;
};

Sound all_of(re::Mp3Decoder& decoder) {
    Sound s;
    int16_t block[2 * 700];
    while (const size_t n = decoder.pull(block, 700)) {
        s.samples.insert(s.samples.end(), block, block + 2 * n);
        s.rates.push_back(decoder.rate());
    }
    return s;
}

}  // namespace

RE_TEST(mp3_decodes_a_tone) {
    const std::string file = tone();
    const std::string tagged = tag(3, std::string(500, '\0')) + file + id3v1("a", "b");
    const auto d = open(tagged);
    check(d != nullptr, "tone opens behind a tag");
    if (!d) return;
    check(d->rate() == 44100, "rate");
    const Sound s = all_of(*d);
    const size_t frames = s.samples.size() / 2;
    check(frames > 22050 && frames < 22050 + 4 * 1152, "half a second: " + std::to_string(frames));
    size_t crossings = 0;
    int loudest = 0;
    bool same = true;
    for (size_t i = 1; i < frames; ++i) {
        if (i >= 4410 && i < 4 * 4410) crossings += (s.samples[2 * i] >= 0) != (s.samples[2 * i - 2] >= 0);
        loudest = std::max(loudest, std::abs(int{s.samples[2 * i]}));
        same = same && s.samples[2 * i] == s.samples[2 * i + 1];
    }
    check(crossings > 262 && crossings < 266, "440 Hz in 0.3 s: " + std::to_string(crossings) + " zero crossings");
    check(loudest > 3000 && same, "audible, mono on both sides: " + std::to_string(loudest));
}

RE_TEST(mp3_refuses_and_survives_broken_files) {
    check(!open("") && !open("RIFF, but no MP3") && !open(std::string(3000000, 'x')), "no MP3");
    check(!open(tag(3, frame(3, "TIT2", std::string("\0Song", 5)))), "only a tag");
    const std::string file = tone();
    check(!open(file.substr(0, 60)), "cut off in the first frame");
    // Every damage ends in a decoder that comes to its end or in none, never in a crash.
    unsigned random = 1;
    for (int run = 0; run < 200; ++run) {
        std::string bad = tag(3 + run % 2, frame(3, "TIT2", std::string("\1\xff\xfeS\0o\0", 7))) + file;
        for (int k = 0; k < 20; ++k) {
            random = random * 1103515245u + 12345u;
            bad[(random >> 8) % bad.size()] = static_cast<char>(random >> 24);
        }
        bad.resize(bad.size() - (random >> 8) % 200);
        tags(bad);
        if (const auto d = open(bad)) check(all_of(*d).samples.size() < 2 * 60000, "damaged file ends");
    }
}

RE_TEST(mp3_tags_of_every_version) {
    const std::string latin("\0Caf\xe9 \x96 1", 9), utf16("\1\xff\xfe\x16\x04x\0\0\0", 9), big("\2\0A\x30\x42", 5);
    const std::string utf8("\3Bj\xc3\xb6rk\0Second", 14);
    for (const int v : {2, 3, 4}) {
        const std::string name = "version 2." + std::to_string(v) + ": ";
        const std::string title = v == 2 ? "TT2" : "TIT2", artist = v == 2 ? "TP1" : "TPE1";
        const std::string picture = frame(v, v == 2 ? "PIC" : "APIC", std::string(300, 'p'));
        re::Mp3Tags t = tags(tag(v, picture + frame(v, title, latin) + frame(v, artist, utf16)));
        check(t.title == "Caf\xc3\xa9 \xe2\x80\x93 1", name + "Latin-1 with a dash of 1252: " + t.title);
        check(t.artist == "\xd0\x96x", name + "UTF-16 with its mark: " + t.artist);
        t = tags(tag(v, frame(v, artist, utf8) + frame(v, title, big) + std::string(40, '\0')));
        check(t.artist == "Bj\xc3\xb6rk" && t.title == "A\xe3\x81\x82", name + "UTF-8 and UTF-16BE");
    }
    const re::Mp3Tags one = tags("sound" + id3v1("Old title", "Old artist   "));
    check(one.title == "Old title" && one.artist == "Old artist", "ID3v1");
    const re::Mp3Tags both = tags(tag(3, frame(3, "TIT2", std::string("\0New", 4))) + id3v1("Old", "Artist"));
    check(both.title == "New" && both.artist == "Artist", "v2 goes first, v1 fills the gap");
    check(tags(tone()).title.empty() && tags("").artist.empty(), "no tags");
}

RE_TEST(mp3_tags_special_cases) {
    const std::string text("\0T\xff\0x", 5);  // unsynchronised: the zero behind 0xff goes
    check(tags(tag(3, frame(3, "TIT2", std::string("\0T\xffx", 4)).insert(13, 1, '\0'), '\x80')).title == "T\xc3\xbfx",
          "2.3 unsynchronised as a whole");
    check(tags(tag(4, frame(4, "TIT2", text, 2))).title == "T\xc3\xbfx", "2.4 unsynchronised frame");
    check(tags(tag(4, frame(4, "TIT2", std::string("\0\0\0\5\0Name", 9), 1))).title == "Name", "2.4 length in front");
    check(tags(tag(3, frame(3, "TIT2", "zipped", '\x80'))).title.empty(), "compressed frame is left out");
    check(
        tags(tag(3, std::string("\0\0\0\6\0\0\0\0\0\0", 10) + frame(3, "TIT2", std::string("\0N", 2)), '\x40')).title ==
            "N",
        "2.3 extended header");
    const std::string wrong = "APIC" + size_bytes(200, 8) + std::string(2, '\0') + std::string(200, 'p');
    check(tags(tag(4, wrong + frame(4, "TIT2", std::string("\0N", 2)))).title == "N", "2.4 with sizes of 2.3");
    check(tags(tag(3, "TIT2" + size_bytes(1u << 30, 8) + "xx" + "abc")).title.empty(), "size beyond the tag");
    check(tags(tag(3, frame(3, "TIT2", std::string("\3\xe9t\xe9", 4)))).title == "\xc3\xa9t\xc3\xa9",
          "wrong UTF-8 is read as Latin-1");
}
