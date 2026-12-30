// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Software mixer without a device: sum, clipping, loop, pan, categories, rate conversion, voice limit, peaks, and one
// fixed scene that has to give the same samples as the mixer it came from.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "re/mixer.h"
#include "re/sim_math.h"
#include "re/test.h"

using re::Mixer;
using re::MixerConfig;
using re::SoundClip;
using re::SoundHandle;
using re::SoundParams;
using re::test::check;

namespace {

constexpr int kEffects = 0, kSpeech = 1, kMusic = 2;

std::shared_ptr<const SoundClip> make_clip(uint32_t rate, uint16_t channels, std::vector<int16_t> samples) {
    auto c = std::make_shared<SoundClip>();
    c->rate = rate;
    c->channels = channels;
    c->samples = std::move(samples);
    return c;
}

std::vector<int16_t> render(Mixer& m, size_t frames) {
    std::vector<int16_t> out(frames * 2);
    m.render(out.data(), frames);
    return out;
}

SoundParams in(int category, bool loop = false) {
    SoundParams p;
    p.category = category;
    p.loop = loop;
    return p;
}

// scene begin
constexpr size_t kSceneFrames = 88200;  // 2 s at 44100 Hz
constexpr size_t kSceneBlock = 441;

// A sine wave, the right channel of a stereo clip at twice the pitch. sim_math gives the same bits on every system.
template <class Clip>
std::shared_ptr<const Clip> sine_clip(uint32_t rate, uint16_t channels, size_t frames, float hz, float level) {
    auto c = std::make_shared<Clip>();
    c->rate = rate;
    c->channels = channels;
    for (size_t i = 0; i < frames; ++i)
        for (uint16_t ch = 0; ch < channels; ++ch) {
            const float step = 6.2831853f * (hz * float(1 + ch)) / float(rate);
            c->samples.push_back(int16_t(std::lround(level * re::sim_math::sin(float(i) * step))));
        }
    return c;
}

// Three clips at 11025, 22050 (stereo, looped) and 44100 Hz, pan left and right, then at fixed frames a volume change,
// a pan change and a stop. Loud enough to clip.
template <class Device, class Clip, class Params>
std::vector<int16_t> play_scene(Device& m) {
    const auto low = sine_clip<Clip>(11025, 1, 11025, 440, 14000);
    const auto ring = sine_clip<Clip>(22050, 2, 5000, 330, 12000);
    const auto high = sine_clip<Clip>(44100, 1, 66150, 997, 20000);
    Params left;
    left.pan = -0.7f;
    Params right;
    right.pan = 0.6f;
    right.loop = true;
    Params quieter;
    quieter.volume = 0.8f;
    const auto a = m.play(low, left);
    const auto b = m.play(ring, right);
    m.play(high, quieter);
    std::vector<int16_t> out(kSceneFrames * 2);
    for (size_t at = 0; at < kSceneFrames; at += kSceneBlock) {
        if (at == 22050) m.set_volume(a, 0.35f);
        if (at == 44100) m.set_pan(b, -0.3f);
        if (at == 66150) m.stop(b);
        m.render(out.data() + at * 2, kSceneBlock);
    }
    return out;
}

uint32_t fnv1a(const std::vector<int16_t>& s) {
    uint32_t h = 0x811c9dc5u;
    for (const int16_t v : s)
        for (const uint32_t byte : {uint32_t(uint16_t(v)) & 0xffu, uint32_t(uint16_t(v)) >> 8}) {
            h ^= byte;
            h *= 0x01000193u;
        }
    return h;
}
// scene end

// Output of the game mixer this one comes from, for the same scene, built with Apple clang on arm64 and
// -ffp-contract=off, -O0 and -O2: the FNV-1a hash of all samples, and every 883rd sample for the builds of other
// compilers.
constexpr uint32_t kSceneHash = 0xfc5d4a0du;
constexpr size_t kExcerptStep = 883;
constexpr int16_t kExcerpt[200] = {
    0,      -7566,  -19662, -13520, -12066, -7032,  -8739,  -4125,  3099,   -14693, -9349,  -25042, -30294, -19454,
    -23350, -6341,  -17174, -6106,  768,    -18399, -1069,  -21025, -20308, 9408,   -17618, -760,   -2014,  -12124,
    9821,   -2607,  21907,  17684,  2688,   22968,  -1684,  10763,  10442,  3656,   19751,  13772,  32767,  25233,
    14329,  20326,  739,    6439,   6648,   22810,  12491,  7951,   10430,  -7575,  8150,   -8592,  -9317,  3575,
    -5191,  4638,   -9039,  -12550, -8346,  -26281, -6144,  -19050, -22204, -4447,  -17625, -6341,  -12917, -20856,
    -15717, -5592,  -5752,  -2523,  -12018, -12590, -15094, -15129, -2151,  -968,   -2004,  12901,  10397,  10080,
    8168,   535,    2212,   4579,   13691,  20304,  12189,  5414,   17188,  5061,   22790,  20536,  7929,   27453,
    10967,  13427,  15718,  1351,   -1368,  2298,   17390,  8971,   -6547,  5499,   -744,   -8361,  972,    -16490,
    -20304, -11310, -10016, -16363, -7890,  -23483, -26591, -16799, -4558,  -7894,  -22324, -10505, -15626, -19091,
    -4297,  -17521, -21855, -4431,  3483,   4368,   -7333,  385,    -3301,  -4533,  14777,  15398,  3070,   11592,
    7471,   5044,   22996,  9885,   2978,   21419,  24776,  23246,  13969,  12808,  0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0};

#if defined(__APPLE__) && defined(__aarch64__)
constexpr bool kHashBuild = true;
#else
constexpr bool kHashBuild = false;
#endif

}  // namespace

RE_TEST(mixer_same_samples_as_before) {
    Mixer m;
    const std::vector<int16_t> out = play_scene<Mixer, SoundClip, SoundParams>(m);
    const uint32_t hash = fnv1a(out);
    check(!kHashBuild || hash == kSceneHash,
          "scene: hash " + std::to_string(hash) + ", " +
              (kHashBuild ? "the same samples as before" : "not fixed for this build"));
    int off = 0;
    for (size_t i = 0; i < 200; ++i)
        if (std::abs(int(out[i * kExcerptStep]) - int(kExcerpt[i])) > 1) ++off;
    check(off == 0, "scene: excerpt within 1 per sample (" + std::to_string(off) + " of 200 off)");
}

RE_TEST(mixer_sum) {
    {
        Mixer m;
        const auto a = make_clip(44100, 1, {1000, 2000, 3000, 4000});
        const auto b = make_clip(44100, 2, {100, -100, 200, -200, 300, -300, 400, -400});
        m.play(a);
        m.play(b);
        const std::vector<int16_t> out = render(m, 6);
        const std::vector<int16_t> want = {1100, 900, 2200, 1800, 3300, 2700, 4400, 3600, 0, 0, 0, 0};
        check(out == want, "mono and stereo: the output is the sum, then silence");
        check(m.voice_count() == 0, "finished sounds are gone");
    }
    {
        Mixer m;
        const auto loud = make_clip(44100, 1, {30000, -30000, 30000});
        m.play(loud);
        m.play(loud);
        const std::vector<int16_t> out = render(m, 3);
        check(out[0] == 32767 && out[1] == 32767 && out[2] == -32768 && out[4] == 32767 && m.clipped() == 6,
              "clipped to 16 bit, 6 values counted (" + std::to_string(m.clipped()) + ")");
    }
}

RE_TEST(mixer_loop_and_pan) {
    {
        Mixer m;
        const SoundHandle h = m.play(make_clip(44100, 1, {1, 2, 3}), in(kEffects, true));
        const std::vector<int16_t> out = render(m, 7);
        bool seamless = true;
        for (size_t i = 0; i < 7; ++i) seamless = seamless && out[i * 2] == int16_t(1 + i % 3);
        check(seamless && m.playing(h), "the loop goes on without a gap");
        m.stop(h);
        check(!m.playing(h) && m.voice_count() == 0, "stop ends the loop");
        check(!m.playing(0), "0 is never playing");
    }
    {
        Mixer m;
        SoundParams p;
        p.pan = -1.0f;
        m.play(make_clip(44100, 1, {1000}), p);
        p.pan = 0.5f;
        p.volume = 0.5f;
        m.play(make_clip(44100, 1, {0, 1000}), p);
        const std::vector<int16_t> out = render(m, 2);
        check(out[0] == 1000 && out[1] == 0 && out[2] == 250 && out[3] == 500,
              "pan left and half right, volume (" + std::to_string(out[0]) + " " + std::to_string(out[1]) + " " +
                  std::to_string(out[2]) + " " + std::to_string(out[3]) + ")");
    }
}

RE_TEST(mixer_rates) {
    {
        // 22050 Hz in 44100 Hz: twice as long, the values between are linear.
        Mixer m;
        m.play(make_clip(22050, 1, {0, 1000, 2000}));
        const std::vector<int16_t> out = render(m, 8);
        check(out[0] == 0 && out[2] == 500 && out[4] == 1000 && out[6] == 1500 && out[8] == 2000 && out[10] == 2000 &&
                  out[12] == 0 && m.voice_count() == 0,
              "22050 Hz: double length, linear values between, then the end");
    }
    {
        MixerConfig config;
        config.rate = 0;
        const Mixer m(config);
        check(m.rate() == 44100, "rate 0 means 44100 Hz");
    }
}

RE_TEST(mixer_categories) {
    Mixer m;
    m.play(make_clip(44100, 1, {1000, 1000, 1000}));
    m.play(make_clip(44100, 1, {2000, 2000, 2000}), in(kSpeech));
    m.play(make_clip(44100, 1, {4000, 4000, 4000}), in(kMusic));
    m.set_category_volume(kMusic, 0.25f);
    m.set_category_volume(kSpeech, 0.0f);
    check(m.category_volume(kMusic) == 0.25f && m.category_volume(kEffects) == 1.0f, "category volumes are kept");
    std::vector<int16_t> out = render(m, 1);
    check(out[0] == 2000, "music 0.25, speech silent (" + std::to_string(out[0]) + ")");
    m.set_master_volume(0.5f);
    out = render(m, 1);
    check(out[0] == 1000, "master volume 0.5 (" + std::to_string(out[0]) + ")");
    m.stop_category(kMusic);
    check(m.voice_count() == 2, "stop_category ends only the music");
    check(m.play(make_clip(44100, 1, {1}), in(-1)) == 0 && m.play(make_clip(44100, 1, {1}), in(4)) == 0,
          "there is no category outside 0 to 3");
    m.set_category_volume(4, 2.0f);
    check(m.category_volume(4) == 0.0f, "no volume outside the categories");
    m.stop_all();
    check(m.voice_count() == 0, "stop_all");
}

// A game that stands still: effects and speech stay where they are, music goes on.
RE_TEST(mixer_hold) {
    {
        Mixer m;
        m.play(make_clip(44100, 1, {1000, 2000}));
        m.play(make_clip(44100, 1, {10, 20}), in(kMusic));
        m.set_hold(true);
        const std::vector<int16_t> held = render(m, 1);
        m.set_hold(false);
        const std::vector<int16_t> on = render(m, 2);
        check(held[0] == 10 && on[0] == 1020 && on[2] == 2000, "held: only music, then the effect from its start");
    }
    {
        MixerConfig config;
        config.held = 1u << kMusic;
        Mixer m(config);
        m.play(make_clip(44100, 1, {1000}));
        m.play(make_clip(44100, 1, {10}), in(kMusic));
        m.set_hold(true);
        check(render(m, 1)[0] == 1000, "the held mask says which categories pause");
    }
}

// Recording faster than 1x: the same effect starts once per video frame, loops and speech are not touched.
RE_TEST(mixer_once_per_frame) {
    Mixer m;
    m.set_once_per_frame(true);
    const auto clip = make_clip(44100, 1, {1000, 1000});
    check(m.play(clip) != 0 && m.play(clip) == 0, "twice in the same frame: once");
    check(m.play(clip, in(kSpeech)) != 0 && m.play(clip, in(kSpeech)) != 0, "speech always");
    check(m.play(clip, in(kEffects, true)) != 0, "loops always");
    m.next_frame();
    check(m.play(clip) != 0, "again in the next frame");
    m.set_once_per_frame(false);
    check(m.play(clip) != 0 && m.play(clip) != 0, "off: every time");
}

RE_TEST(mixer_full) {
    const auto clip = make_clip(44100, 1, std::vector<int16_t>(100, 1));
    {
        Mixer m;
        for (size_t i = 0; i < 32 + 5; ++i) m.play(clip);
        check(m.voice_count() == 32, "at most 32 voices");
    }
    MixerConfig config;
    config.max_voices = 2;
    {
        Mixer m(config);
        const SoundHandle first = m.play(clip, in(kSpeech));
        const SoundHandle second = m.play(clip);
        const SoundHandle third = m.play(clip);
        check(third != 0 && !m.playing(first) && m.playing(second), "full: the oldest voice without loop goes");
    }
    {
        config.evictable = 1u << kEffects;
        Mixer m(config);
        const SoundHandle speech = m.play(clip, in(kSpeech));
        const SoundHandle effect = m.play(clip);
        const SoundHandle next = m.play(clip, in(kMusic));
        check(next != 0 && m.playing(speech) && !m.playing(effect), "only an evictable category is displaced");
        check(m.play(clip) == 0 && m.voice_count() == 2, "none to displace: the new sound stays silent");
    }
    {
        config.evictable = 0xFFFFFFFFu;
        Mixer m(config);
        const SoundHandle loop = m.play(clip, in(kEffects, true));
        const SoundHandle other = m.play(clip, in(kEffects, true));
        check(m.play(clip) == 0 && m.playing(loop) && m.playing(other), "loops are never displaced");
    }
}

RE_TEST(mixer_gains) {
    Mixer m;
    m.set_category_volume(kSpeech, 0.5f);
    const SoundHandle h = m.play(make_clip(44100, 1, {1000, 1000, 1000}), in(kSpeech, true));
    m.set_gains(h, 0.2f, 0.8f);
    std::vector<int16_t> out = render(m, 1);
    check(out[0] == 100 && out[1] == 400,
          "gains times category volume (" + std::to_string(out[0]) + " " + std::to_string(out[1]) + ")");
    m.set_master_volume(0.5f);
    out = render(m, 1);
    check(out[0] == 50 && out[1] == 200, "master volume on top");
    m.set_master_volume(1.0f);
    m.set_volume(h, 1.0f);
    out = render(m, 1);
    check(out[0] == 500 && out[1] == 500, "set_volume replaces the gains again");
    m.set_gains(h, 1.0f, 0.0f);
    m.set_pan(h, 1.0f);
    out = render(m, 1);
    check(out[0] == 0 && out[1] == 500, "set_pan too");
}

RE_TEST(mixer_position) {
    Mixer m;
    const SoundHandle h = m.play(make_clip(22050, 1, std::vector<int16_t>(22050, 1)));
    check(m.position_ms(h) == 0, "starts at 0 ms");
    render(m, 4410);
    check(m.position_ms(h) == 100, "100 ms after 4410 frames (" + std::to_string(m.position_ms(h)) + ")");
    m.stop(h);
    check(m.position_ms(h) == -1 && m.position_ms(0) == -1, "-1 when the sound is gone");
}

RE_TEST(mixer_peaks) {
    Mixer m;
    m.play(make_clip(44100, 2, {-3000, 1000, 2000, -500}));
    render(m, 2);
    int left = 0, right = 0;
    m.take_peaks(left, right);
    check(left == 3000 && right == 1000, "highest level per side");
    m.take_peaks(left, right);
    check(left == 0 && right == 0, "read once");
    const auto loud = make_clip(44100, 1, {-30000});
    m.play(loud);
    m.play(loud);
    render(m, 1);
    m.take_peaks(left, right);
    check(left == 32767 && right == 32767, "a clipped -32768 counts as 32767");
}
