// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Software mixer without a device: sum, clipping, loop, pan, categories, rate conversion, voice limit, peaks, and one
// fixed scene that has to give the same samples as the mixer it came from. Streams: loop, end, intro, a feed that runs
// empty, position, errors, two threads.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "re/clock.h"
#include "re/file.h"
#include "re/mixer.h"
#include "re/pcm_feed.h"
#include "re/sim_math.h"
#include "re/test.h"

using re::Mixer;
using re::MixerConfig;
using re::PcmFeed;
using re::PcmSource;
using re::SoundClip;
using re::SoundHandle;
using re::SoundParams;
using re::WaveStream;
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

std::shared_ptr<WaveStream> make_stream(uint32_t rate, uint16_t channels, const std::vector<int16_t>& samples) {
    return std::make_shared<WaveStream>(re::encode_wav(samples.data(), samples.size() / channels, channels, rate));
}

// The left side of the output.
std::vector<int16_t> left_of(const std::vector<int16_t>& stereo) {
    std::vector<int16_t> out;
    for (size_t i = 0; i < stereo.size(); i += 2) out.push_back(stereo[i]);
    return out;
}

std::string text(const std::vector<int16_t>& samples) {
    std::string out;
    for (const int16_t v : samples) out += std::to_string(v) + " ";
    return out;
}

// A ramp from 1 on: every sample says where it is.
std::vector<int16_t> ramp(size_t frames) {
    std::vector<int16_t> out(frames);
    for (size_t i = 0; i < frames; ++i) out[i] = int16_t(i + 1);
    return out;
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

RE_TEST(mixer_clip_and_stream_checksum) {
    Mixer m;
    SoundParams clip = in(kEffects, true);
    clip.volume = 0.75f;
    clip.pan = -0.25f;
    const SoundHandle effect = m.play(make_clip(16000, 1, {200, -900, 1234, 3210, -1800}), clip);
    const SoundHandle music =
        m.play(make_stream(32000, 2, {3000, -700, 20000, 7000, -17000, 400, 900, 1200}), in(kMusic, true));
    m.play(make_clip(48000, 2, {32767, -32000, 100, -500, 30000, -20000}), in(kSpeech));
    m.set_gains(music, 0.4f, 0.8f);
    m.set_category_volume(kEffects, 0.6f);
    m.set_category_volume(kMusic, 0.7f);
    m.set_master_volume(1.25f);

    std::vector<int16_t> out = render(m, 71);
    m.set_volume(effect, 0.3f);
    m.set_master_volume(0.9f);
    for (size_t frames : {size_t(9), size_t(257)}) {
        const auto block = render(m, frames);
        out.insert(out.end(), block.begin(), block.end());
    }
    const uint32_t hash = fnv1a(out);
    check(hash == 0x6cf6125cu, "mixed clips and stream checksum: " + std::to_string(hash));
}

RE_TEST(mixer_clip_start_offset) {
    MixerConfig config;
    config.rate = 8;
    Mixer m(config);
    const auto clip = make_clip(8, 1, {100, 200, 300, 400});
    SoundParams p;
    p.start_seconds = 0.1875;
    check(m.play(clip, p) != 0 && left_of(render(m, 4)) == std::vector<int16_t>({250, 350, 400, 0}),
          "a fractional offset starts between source frames");
    p.start_seconds = 0.5;
    check(m.play(clip, p) == 0, "an offset at the end is refused");
    p.start_seconds = 0.6875;
    check(m.play(clip, p) == 0, "an offset past the end is refused");
    p.loop = true;
    const SoundHandle loop = m.play(clip, p);
    check(loop != 0 && left_of(render(m, 3)) == std::vector<int16_t>({250, 350, 250}),
          "a loop wraps the offset and interpolates across the seam");
    m.stop(loop);
    p.loop = false;
    for (double offset : {-1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        p.start_seconds = offset;
        check(m.play(clip, p) != 0 && left_of(render(m, 4))[0] == 100, "negative and non-finite offsets start at zero");
    }
    p.start_seconds = (std::numeric_limits<double>::max)();
    check(m.play(clip, p) == 0, "a huge non-looping offset is refused");
    p.loop = true;
    check(m.play(clip, p) != 0 && left_of(render(m, 1))[0] == 100, "a huge looping offset wraps before conversion");
}

RE_TEST(mixer_clip_and_stream_speed) {
    const std::vector<int16_t> samples = {100, 200, 300, 400, 500, 600, 700, 800};
    for (const bool stream : {false, true}) {
        Mixer m;
        SoundParams p;
        p.speed = 2.0;
        const auto play = [&] {
            return stream ? m.play(make_stream(44100, 1, samples), p) : m.play(make_clip(44100, 1, samples), p);
        };
        const SoundHandle fast = play();
        check(left_of(render(m, 2)) == std::vector<int16_t>({100, 300}), "2x starts with a two-frame step");
        m.set_speed(fast, 0.5);
        check(left_of(render(m, 4)) == std::vector<int16_t>({500, 550, 600, 650}),
              "changing to half speed keeps the source cursor");
        m.stop(fast);

        p.speed = 0.5;
        const SoundHandle slow = play();
        check(left_of(render(m, 2)) == std::vector<int16_t>({100, 150}), "half speed starts with a half-frame step");
        m.set_speed(slow, 2.0);
        check(left_of(render(m, 2)) == std::vector<int16_t>({200, 400}), "changing to double speed keeps the cursor");
    }
}

RE_TEST(mixer_speed_across_intro) {
    Mixer m;
    SoundParams p;
    p.speed = 0.5;
    p.loop = true;
    const SoundHandle h = m.play(make_stream(44100, 1, {10, 20, 30}), make_stream(22050, 1, {100, 200, 300}), p);
    check(left_of(render(m, 1)) == std::vector<int16_t>({10}), "the intro starts at the requested speed");
    m.set_speed(h, 2.0);
    check(left_of(render(m, 5)) == std::vector<int16_t>({15, 30, 175, 275, 150}),
          "the changed speed and fractional transition carry into the next source and its loop");
}

RE_TEST(mixer_invalid_speed) {
    const auto clip = make_clip(44100, 1, {10, 20, 30, 40});
    for (double invalid :
         {0.0, -2.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        Mixer m;
        SoundParams p;
        p.speed = invalid;
        const SoundHandle h = m.play(clip, p);
        check(left_of(render(m, 2)) == std::vector<int16_t>({10, 20}), "an invalid initial speed uses unit speed");
        m.set_speed(h, 2.0);
        m.set_speed(h, invalid);
        check(left_of(render(m, 2)) == std::vector<int16_t>({30, 40}) && !m.playing(h),
              "an invalid live speed resets to unit speed");
    }
    Mixer m;
    SoundParams p;
    p.speed = (std::numeric_limits<double>::max)();
    m.play(make_stream(44100, 1, {10, 20}), p);
    check(left_of(render(m, 2)) == std::vector<int16_t>({10, 0}), "a huge speed crosses the end safely");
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
RE_TEST(mixer_pause_voice_and_hold) {
    Mixer m;
    const SoundHandle h = m.play(make_clip(44100, 1, {10, 20, 30}), in(kEffects, true));
    m.play(make_clip(44100, 1, {100, 200, 300, 400, 500}), in(kMusic, true));
    check(left_of(render(m, 1))[0] == 110, "the two voices play together");
    m.set_paused(h, true);
    check(left_of(render(m, 1))[0] == 200 && m.playing(h) && m.voice_count() == 2,
          "a paused voice stays registered and silent while another plays");
    m.set_hold(true);
    m.set_paused(h, false);
    check(left_of(render(m, 1))[0] == 300, "clearing a voice pause does not release a category hold");
    m.set_paused(h, true);
    m.set_hold(false);
    check(left_of(render(m, 1))[0] == 400, "clearing the category hold does not release a voice pause");
    m.set_paused(h, false);
    check(left_of(render(m, 1))[0] == 520, "the voice resumes from the same sample");
}

RE_TEST(mixer_paused_stream_played) {
    Mixer m;
    auto feed = std::make_shared<PcmFeed>(44100, uint16_t(1));
    const int16_t samples[] = {10, 20, 30, 40, 50, 60};
    feed->push(samples, 6);
    const SoundHandle h = m.play(feed, in(kMusic));
    render(m, 2);
    check(feed->frames_played() == 2, "the stream has played two frames before pause");
    m.set_paused(h, true);
    check(left_of(render(m, 5)) == std::vector<int16_t>(5, 0) && feed->frames_played() == 2 && feed->underruns() == 0 &&
              m.playing(h),
          "a paused stream reports neither playback nor an underrun");
    m.set_paused(h, false);
    check(left_of(render(m, 2)) == std::vector<int16_t>({30, 40}) && feed->frames_played() == 4,
          "a resumed stream reports the frames it played since resuming");
}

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

RE_TEST(mixer_source_frame_position) {
    const std::vector<int16_t> samples = {100, 200, 300};
    for (const bool stream : {false, true}) {
        Mixer m;
        SoundParams p;
        p.speed = 0.5;
        const auto play = [&] {
            return stream ? m.play(make_stream(44100, 1, samples), p) : m.play(make_clip(44100, 1, samples), p);
        };
        const SoundHandle h = play();
        check(m.position_frames(h) == 0.0, "the voice starts at source frame zero");
        render(m, 1);
        check(m.position_frames(h) == 0.5 && m.position_ms(h) == 0, "position includes a fractional source frame");
        m.set_paused(h, true);
        render(m, 2);
        check(m.position_frames(h) == 0.5, "a paused voice keeps its fractional cursor");
        m.set_paused(h, false);
        render(m, 5);
        check(m.position_frames(h) == -1.0 && m.position_frames(0) == -1.0, "an ended voice differs from frame zero");

        p.loop = true;
        p.speed = 2.0;
        const SoundHandle loop = play();
        render(m, 2);
        check(m.position_frames(loop) == 1.0, "the cursor wraps even when a step crosses the seam at the block end");
        render(m, 1);
        check(m.position_frames(loop) == 0.0 && m.playing(loop), "exactly at a loop seam the cursor is zero");
        m.stop(loop);
        check(m.position_frames(loop) == -1.0, "a stopped voice has no cursor");
    }
    Mixer m;
    SoundParams offset;
    offset.start_seconds = 1.5 / 44100;
    check(std::abs(m.position_frames(m.play(make_clip(44100, 1, samples), offset)) - 1.5) < 1e-9,
          "clip position includes its starting offset");
}

RE_TEST(mixer_source_frame_position_after_intro) {
    Mixer m;
    SoundParams p;
    p.speed = 2.0;
    const SoundHandle h = m.play(make_stream(44100, 1, {10, 20, 30}), make_stream(22050, 1, {100, 200, 300}), p);
    render(m, 2);
    check(m.position_frames(h) == 0.5,
          "the position immediately uses the next source's frame rate across the intro end");
    check(left_of(render(m, 1))[0] == 150 && m.position_frames(h) == 1.5,
          "querying a position neither reads nor advances the source");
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

// Longer than what the mixer reads ahead, and three rounds in blocks of an odd size.
RE_TEST(mixer_mix_hook) {
    Mixer m;
    SoundParams tagged = in(kEffects);
    tagged.send = true;
    const SoundHandle effect = m.play(make_clip(44100, 2, {1000, -200, 200, -600}), tagged);
    m.set_gains(effect, 0.25f, 0.75f);
    m.set_category_volume(kEffects, 0.5f);
    tagged.category = kMusic;
    tagged.volume = 0.5f;
    tagged.pan = -1.0f;
    m.play(make_stream(44100, 1, {200, 400}), tagged);
    m.play(make_clip(44100, 1, {40, 80}), in(kSpeech));
    m.set_master_volume(2.0f);

    std::vector<size_t> blocks;
    m.set_mix_hook([&](float* stereo, const float* send, size_t frames) {
        blocks.push_back(frames);
        if (blocks.size() == 1) {
            check(frames == 2 && stereo[0] == 265.0f && stereo[1] == -35.0f && stereo[2] == 305.0f &&
                      stereo[3] == -145.0f,
                  "the hook sees both voices and dry-only audio before master gain");
            check(frames == 2 && send[0] == 250.0f && send[1] == 125.0f,
                  "the send uses each tagged voice's channel average and greater gain");
            for (size_t i = 0; i < frames; ++i) {
                stereo[i * 2] += send[i];
                stereo[i * 2 + 1] = 20000.0f;
            }
        } else {
            for (size_t i = 0; i < frames; ++i) {
                check(send[i] == 0.0f, "the mono send is reset for each block");
                stereo[i * 2] += 7.0f;
            }
        }
    });
    check(render(m, 2) == std::vector<int16_t>({1030, 32767, 860, 32767}) && m.clipped() == 2,
          "master gain and clipping follow the hook");
    check(m.voice_count() == 0 && render(m, 3) == std::vector<int16_t>({14, 0, 14, 0, 14, 0}),
          "the hook can supply a tail in a silent block");
    m.play(make_clip(44100, 1, {40}), in(kSpeech));
    check(render(m, 1) == std::vector<int16_t>({94, 80}), "a voice without send still reaches the hook");
    render(m, 0);
    check(blocks == std::vector<size_t>({2, 3, 1, 0}), "the hook runs once per render, including a zero-length block");
    m.set_mix_hook({});
    m.play(make_clip(44100, 1, {40}), tagged);
    check(render(m, 1) == std::vector<int16_t>({40, 0}) && blocks.size() == 4,
          "clearing the hook discards the send and uses the ordinary output");
}

RE_TEST(mixer_mix_hook_two_threads) {
    Mixer m;
    const SoundHandle h = m.play(make_clip(44100, 1, {100, 100}), in(kEffects, true));
    size_t calls = 0;
    const auto set_hook = [&](float gain) {
        m.set_mix_hook([&, gain](float* stereo, const float*, size_t frames) {
            ++calls;
            for (size_t i = 0; i < frames * 2; ++i) stereo[i] += gain;
        });
    };
    set_hook(10.0f);
    bool stable = true;
    std::thread output([&] {
        std::array<int16_t, 34> samples{};
        for (size_t i = 0; i < 500; ++i) {
            m.render(samples.data(), samples.size() / 2);
            const int16_t first = samples[0];
            stable = stable && (first == 10 || first == 20 || first == 110 || first == 120) &&
                     std::all_of(samples.begin(), samples.end(), [first](int16_t sample) { return sample == first; });
            std::this_thread::yield();
        }
    });
    for (size_t i = 0; i < 500; ++i) {
        set_hook(i % 2 == 0 ? 20.0f : 10.0f);
        m.set_paused(h, i % 2 == 0);
        m.set_speed(h, i % 2 == 0 ? 0.5 : 2.0);
        std::this_thread::yield();
    }
    output.join();
    check(stable && calls == 500, "render serializes a changing hook and voice controls for each whole block");
}

RE_TEST(mixer_stream_loop) {
    Mixer m;
    constexpr size_t kFrames = 10000;
    const SoundHandle h = m.play(make_stream(44100, 1, ramp(kFrames)), in(kMusic, true));
    std::vector<int16_t> out;
    while (out.size() < 3 * kFrames) {
        const std::vector<int16_t> part = left_of(render(m, 441));
        out.insert(out.end(), part.begin(), part.end());
    }
    size_t off = 0;
    for (size_t i = 0; i < out.size(); ++i)
        if (out[i] != int16_t(i % kFrames + 1)) ++off;
    check(off == 0 && m.playing(h), "after the last sample comes the first (" + std::to_string(off) + " off)");
}

// With and without a loop, at another rate and with rounds as short as one frame: the same samples as the clip.
RE_TEST(mixer_stream_same_as_clip) {
    struct Case {
        uint32_t rate;
        uint16_t channels;
        size_t frames;
        bool loop;
    };
    for (const Case c : {Case{11025, 1, 6000, false}, Case{22050, 2, 5000, true}, Case{48000, 2, 9000, true},
                         Case{96000, 1, 20000, false}, Case{192000, 1, 3, true}, Case{22050, 1, 1, true}}) {
        const auto clip = sine_clip<SoundClip>(c.rate, c.channels, c.frames, 440, 14000);
        Mixer a, b;
        const SoundHandle ha = a.play(clip, in(kEffects, c.loop));
        const SoundHandle hb = b.play(make_stream(c.rate, c.channels, clip->samples), in(kEffects, c.loop));
        bool same = true;
        for (size_t at = 0, piece = 333; at < 40000; at += piece, piece = piece * 7 % 4999 + 17)
            same = same && render(a, piece) == render(b, piece) && a.playing(ha) == b.playing(hb);
        check(same, "stream like clip: " + std::to_string(c.rate) + " Hz, " + std::to_string(c.frames) + " frames" +
                        (c.loop ? ", loop" : ""));
    }
}

RE_TEST(mixer_stream_end) {
    Mixer m;
    auto stream = make_stream(44100, 1, {1, 2, 3});
    const std::weak_ptr<WaveStream> alive = stream;
    const SoundHandle h = m.play(std::move(stream));
    check(m.playing(h) && !alive.expired(), "the mixer keeps the stream");
    const std::vector<int16_t> out = left_of(render(m, 5));
    check(out == std::vector<int16_t>({1, 2, 3, 0, 0}), "a stream plays once, then silence: " + text(out));
    check(!m.playing(h) && m.voice_count() == 0 && alive.expired(), "its end frees the voice and the stream");

    m.play(make_stream(44100, 1, {1, 2, 3}));
    render(m, 3);
    check(m.voice_count() == 0, "it ends with the block that has the last frame");
    check(m.play(make_stream(44100, 1, {})) == 0, "an empty stream does not start");
    check(m.play(std::shared_ptr<PcmSource>()) == 0, "no source, no sound");
    check(m.play(make_stream(44100, 1, {1}), in(4)) == 0, "no category 4");
}

RE_TEST(mixer_stream_from_file) {
    const std::vector<int16_t> samples = ramp(5000);
    const std::string path = re::join_path(re::executable_dir(), "mixer_stream.wav");
    check(re::write_file(path, re::encode_wav(samples.data(), samples.size(), 1, 44100)), "file written");
    {
        Mixer m;
        m.play(std::make_shared<WaveStream>(std::make_shared<const re::MappedFile>(path)));
        check(left_of(render(m, 5000)) == samples, "streams from a mapped file");
        auto middle = std::make_shared<WaveStream>(std::make_shared<const re::MappedFile>(path));
        middle->decoder().seek(4000);
        m.play(middle);
        check(render(m, 1)[0] == 4001, "a source plays from where it stands");
    }
    check(re::remove_file(path), "the file is closed again");
    bool refused = false;
    try {
        const WaveStream broken(std::vector<uint8_t>{1, 2, 3});
    } catch (const std::exception&) {
        refused = true;
    }
    check(refused, "no WAV file: an exception");
}

// Film sound: another thread is late.
RE_TEST(mixer_feed) {
    Mixer m;
    const auto feed = std::make_shared<PcmFeed>(44100, uint16_t(1));
    const SoundHandle h = m.play(feed, in(kMusic));
    check(h != 0 && render(m, 4) == std::vector<int16_t>(8, 0) && m.playing(h), "empty and open: silent, still there");
    check(feed->underruns() == 1 && feed->frames_played() == 0, "one gap per render, nothing played");
    const int16_t first[] = {1, 2, 3, 4};
    feed->push(first, 4);
    check(feed->queued() == 4 && feed->frames_pushed() == 4, "waiting for the mixer");
    std::vector<int16_t> out = left_of(render(m, 2));
    check(out == std::vector<int16_t>({1, 2}) && feed->underruns() == 1, "comes back after push: " + text(out));
    check(feed->queued() == 0 && feed->frames_played() == 2, "fetched 4, played 2");
    // The last frame waits for its neighbour: the mixer needs both to calculate between them.
    out = left_of(render(m, 4));
    check(out == std::vector<int16_t>({3, 0, 0, 0}) && feed->underruns() == 2, "too little: " + text(out));
    const int16_t second[] = {5, 6};
    feed->push(second, 2);
    feed->close();
    feed->push(first, 4);
    check(feed->closed() && !feed->drained() && feed->frames_pushed() == 6, "closed: takes nothing more");
    out = left_of(render(m, 5));
    check(out == std::vector<int16_t>({4, 5, 6, 0, 0}), "goes on without a loss: " + text(out));
    check(feed->drained() && !m.playing(h) && feed->frames_played() == 6 && feed->underruns() == 2,
          "drained ends the voice, that is no gap");
    check(m.play(feed) == 0, "a drained feed does not start again");
    bool refused = false;
    try {
        const PcmFeed bad(44100, 3);
    } catch (const std::exception&) {
        refused = true;
    }
    check(refused, "three channels are refused");
}

// The picture of a film follows frames_played(): it must never run ahead by what the mixer only read.
RE_TEST(mixer_feed_played) {
    for (const uint32_t rate : {11025u, 22050u, 44100u, 48000u}) {
        Mixer m;
        const auto feed = std::make_shared<PcmFeed>(rate, uint16_t(2));
        const std::vector<int16_t> second(size_t(rate) * 2, 100);
        feed->push(second.data(), rate);
        m.play(feed);
        bool behind = true;
        uint64_t written = 0;
        for (size_t piece = 1; written < 40000; piece = piece * 5 % 997 + 1) {
            render(m, piece);
            written += piece;
            // Rounded up: at a higher rate than the output a step passes more than one frame.
            const uint64_t heard = (written * rate + 44099) / 44100;
            behind = behind && feed->frames_played() <= heard && feed->frames_played() + 2 >= heard;
        }
        check(behind, "played is what render wrote, " + std::to_string(rate) + " Hz");
    }
}

RE_TEST(mixer_intro) {
    {
        Mixer m;
        const SoundHandle h = m.play(make_stream(44100, 1, {1, 2, 3}), make_stream(44100, 1, {7, 8}), in(kMusic, true));
        std::vector<int16_t> out = left_of(render(m, 4));
        const std::vector<int16_t> rest = left_of(render(m, 4));
        out.insert(out.end(), rest.begin(), rest.end());
        check(out == std::vector<int16_t>({1, 2, 3, 7, 8, 7, 8, 7}) && m.playing(h),
              "intro 1 2 3, then the loop 7 8 across two blocks: " + text(out));
    }
    // From 22050 Hz mono to 44100 Hz stereo under the same handle.
    for (const bool loop : {true, false}) {
        Mixer m;
        auto intro = make_stream(22050, 1, {100, 200});
        const std::weak_ptr<WaveStream> alive = intro;
        const SoundHandle h = m.play(std::move(intro), make_stream(44100, 2, {1, -1, 2, -2, 3, -3}), in(kMusic, loop));
        const std::vector<int16_t> head = render(m, 5);
        check(head == std::vector<int16_t>({100, 100, 150, 150, 200, 200, 200, 200, 1, -1}) && m.playing(h),
              "another rate and stereo without a gap: " + text(head));
        check(alive.expired(), "the intro is freed when it is over");
        const std::vector<int16_t> tail = render(m, 3);
        const std::vector<int16_t> want =
            loop ? std::vector<int16_t>({2, -2, 3, -3, 1, -1}) : std::vector<int16_t>({2, -2, 3, -3, 0, 0});
        check(tail == want && m.playing(h) == loop,
              std::string(loop ? "the second part loops: " : "without loop the voice ends: ") + text(tail));
    }
    {
        // 66150 Hz: two output frames pass three of the source, so the intro ends within a step.
        Mixer m;
        m.play(make_stream(66150, 1, {10, 20}), make_stream(22050, 1, {100, 200, 300}), in(kMusic));
        const std::vector<int16_t> out = left_of(render(m, 4));
        // Third output frame: 1 source frame behind the end of the intro is a third of a frame of the second part.
        check(out == std::vector<int16_t>({10, 20, 133, 183}), "the rest of the step counts in time: " + text(out));
    }
    {
        Mixer m;
        const SoundHandle h = m.play(make_stream(44100, 1, {1, 2}), nullptr, in(kMusic, true));
        const std::vector<int16_t> out = left_of(render(m, 4));
        check(out == std::vector<int16_t>({1, 2, 1, 2}) && m.playing(h), "without a second part the first one loops");
        check(m.play(nullptr, make_stream(44100, 1, {1})) == 0, "no intro, no sound");
    }
    {
        Mixer m;
        const SoundHandle h = m.play(make_stream(44100, 1, {1, 2}), make_stream(44100, 1, {7}), in(kMusic));
        const std::vector<int16_t> head = left_of(render(m, 2));
        check(head == std::vector<int16_t>({1, 2}) && m.playing(h), "the intro ends with the block: the voice stays");
        check(render(m, 1)[0] == 7 && !m.playing(h), "and goes on with the second part");
    }
}

RE_TEST(mixer_stream_position) {
    Mixer m;
    const SoundHandle h = m.play(make_stream(22050, 1, std::vector<int16_t>(22050, 1)), in(kMusic, true));
    check(m.position_ms(h) == 0, "starts at 0 ms");
    render(m, 4410);
    check(m.position_ms(h) == 100, "100 ms after 4410 frames (" + std::to_string(m.position_ms(h)) + ")");
    render(m, 39689);
    check(m.position_ms(h) == 999,
          "999 ms at the last frame, the next round is already read (" + std::to_string(m.position_ms(h)) + ")");
    render(m, 11027);
    check(m.position_ms(h) == 250, "after the rewind it counts from 0 (" + std::to_string(m.position_ms(h)) + ")");

    const SoundHandle song = m.play(make_stream(44100, 1, std::vector<int16_t>(4410, 1)),
                                    make_stream(22050, 1, std::vector<int16_t>(4410, 1)));
    render(m, 4410 + 2206);
    check(m.position_ms(song) == 50,
          "the part after the intro counts from its own start (" + std::to_string(m.position_ms(song)) + ")");
}

namespace {

// Gives the numbers 1, 2, 3 ... in pieces, and does what a test asks for.
class OddSource : public PcmSource {
public:
    uint32_t rate() const override { return 44100; }
    uint16_t channels() const override { return 1; }
    size_t read(int16_t* out, size_t frames) override {
        if (given == throw_at) throw std::runtime_error("broken on purpose");
        const size_t n = (std::min)({frames, piece, total - given});
        for (size_t i = 0; i < n; ++i) out[i] = int16_t(++given);
        return n;
    }
    bool ended() const override { return given == total; }
    bool rewind() override {
        ++rewinds;
        if (!can_rewind) return false;
        given = 0;
        if (empty_after_rewind) total = 0;
        return true;
    }

    size_t piece = 3, total = 1000, throw_at = SIZE_MAX, given = 0;
    bool can_rewind = true, empty_after_rewind = false;
    int rewinds = 0;
};

}  // namespace

RE_TEST(mixer_source_rules) {
    {
        Mixer m;
        const auto source = std::make_shared<OddSource>();
        m.play(source);
        check(left_of(render(m, 1000)) == ramp(1000) && m.voice_count() == 0, "small pieces are no gap");
    }
    {
        Mixer m;
        const auto broken = std::make_shared<OddSource>();
        broken->throw_at = 6;
        const SoundHandle h = m.play(broken);
        const SoundHandle other = m.play(make_clip(44100, 1, std::vector<int16_t>(100, 1000)));
        const std::vector<int16_t> out = left_of(render(m, 10));
        check(!m.playing(h) && m.playing(other) && out[9] == 1000, "an exception ends only this voice: " + text(out));
        check(broken.use_count() == 1, "and frees the source");
    }
    {
        Mixer m;
        const auto stuck = std::make_shared<OddSource>();
        stuck->total = 2;
        stuck->can_rewind = false;
        const SoundHandle h = m.play(stuck, in(kMusic, true));
        const std::vector<int16_t> out = left_of(render(m, 4));
        check(out == std::vector<int16_t>({1, 2, 0, 0}) && !m.playing(h) && stuck->rewinds > 0,
              "a source that cannot rewind plays once: " + text(out));
    }
    {
        Mixer m;
        const auto once = std::make_shared<OddSource>();
        once->total = 2;
        once->empty_after_rewind = true;
        const SoundHandle h = m.play(once, in(kMusic, true));
        render(m, 4);
        check(!m.playing(h) && once->rewinds == 1, "nothing after the rewind: the voice ends instead of hanging");
    }
}

// A source whose release calls the mixer: with the lock still held that would hang or fail.
RE_TEST(mixer_stream_released_outside_the_lock) {
    class Last : public OddSource {
    public:
        Last(Mixer& mixer, int& count) : mixer_(mixer), count_(count) {}
        ~Last() override {
            std::atomic<bool> free{false};
            std::thread other([&] {
                mixer_.voice_count();
                free = true;
            });
            for (int i = 0; i < 200 && !free; ++i) re::sleep_ms(5);
            if (free) {
                other.join();
                ++count_;
            } else {
                other.detach();  // it hangs at the lock: the test fails, but goes on
            }
        }

    private:
        Mixer& mixer_;
        int& count_;
    };
    MixerConfig config;
    config.max_voices = 1;
    Mixer m(config);
    int freed = 0;
    const auto start = [&](size_t total = 1000) {
        auto s = std::make_shared<Last>(m, freed);
        s->total = total;
        return m.play(std::move(s));
    };
    m.stop(start());
    check(freed == 1, "stop");
    start();
    m.stop_all();
    check(freed == 2, "stop_all");
    start();
    m.stop_category(kEffects);
    check(freed == 3, "stop_category");
    start();
    start(5);
    check(freed == 4, "displaced by a new voice");
    render(m, 10);
    check(freed == 5 && m.voice_count() == 0, "played to the end");
    m.play(make_clip(44100, 1, {1, 2}), in(kEffects, true));
    check(start() == 0 && freed == 6, "refused because only a loop plays");
}

RE_TEST(mixer_stream_voices) {
    MixerConfig config;
    config.max_voices = 1;
    Mixer m(config);
    const SoundHandle song = m.play(make_stream(44100, 1, ramp(10)), make_stream(44100, 1, ramp(10)), in(kMusic, true));
    check(m.play(make_clip(44100, 1, {1})) == 0 && m.playing(song), "a looped song is not displaced during its intro");
    m.set_gains(song, 1.0f, 0.0f);
    m.set_category_volume(kMusic, 2.0f);
    const std::vector<int16_t> out = render(m, 1);
    check(out[0] == 2 && out[1] == 0, "gains and category volume count for streams");

    const auto feed = std::make_shared<PcmFeed>(44100, uint16_t(1));
    m.stop_all();
    const SoundHandle speech = m.play(feed, in(kSpeech));
    m.set_hold(true);
    render(m, 10);
    check(m.playing(speech) && feed->underruns() == 0, "a held voice reads nothing, so it has no gap");
}

// The game thread starts and stops while the thread of the sound output renders and a third one feeds.
RE_TEST(mixer_two_threads) {
    Mixer m;
    std::atomic<bool> stop{false};
    std::atomic<uint64_t> blocks{0};
    std::thread output([&] {
        std::vector<int16_t> out(441 * 2);
        while (!stop) {
            m.render(out.data(), 441);
            ++blocks;
            re::sleep_ms(1);  // a sound output pauses too; without it the other thread hardly ever gets the lock
        }
    });
    const auto feed = std::make_shared<PcmFeed>(22050, uint16_t(1));
    const std::vector<int16_t> samples = ramp(700);
    m.play(feed, in(kMusic, true));
    uint64_t started = 0;
    const double begin = re::now_seconds();
    while (re::now_seconds() - begin < 2.0) {
        const SoundHandle a = m.play(make_stream(22050, 1, samples), in(kEffects, started % 2 == 0));
        const SoundHandle b = m.play(make_stream(44100, 1, samples), make_stream(11025, 2, samples), in(kMusic, true));
        // At most a second ahead: this loop is faster than the output and would fill the memory.
        if (feed->queued() < feed->rate()) feed->push(samples.data(), samples.size());
        m.position_ms(b);
        if (a) ++started;
        m.stop(b);
        if (started % 16 == 0) m.stop_category(kEffects);
    }
    stop = true;
    output.join();
    check(started > 0 && blocks > 0 && feed->frames_played() <= feed->frames_pushed(),
          std::to_string(started) + " started in 2 s, " + std::to_string(blocks) + " blocks");
    m.stop_all();
    check(m.voice_count() == 0 && feed.use_count() == 1, "all streams are freed");
}
