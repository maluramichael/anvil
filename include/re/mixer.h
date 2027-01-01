// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Software mixer: many sounds at the same time, each with volume, pan, loop and its own sample rate, summed in float
// and mixed to 16 bit stereo at the output rate (linear interpolation, linear balance, clipped). Every voice belongs
// to a category with its own volume; what a category means belongs to the game. Short sounds are clips in memory, long
// ones come piece by piece from a PcmSource: a WAV file (WaveStream), sound that another thread hands over (PcmFeed in
// re/pcm_feed.h) or the game's own decoder. It needs no device: re::sdl::AudioOutput or the game's own output pulls
// render(), tests mix into a buffer. Voices can run at different speeds, pause independently and report their
// fractional source position. A mix hook can process the stereo sum and an optional mono send before master volume.
// All public calls are thread safe. Link anvil::audio.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "re/file.h"
#include "re/lock.h"
#include "re/wave.h"

namespace re {

// Id of a running sound. 0: no sound. Ids are not used again.
using SoundHandle = uint32_t;

struct MixerConfig {
    uint32_t rate = 44100;  // output rate, 0: 44100
    size_t max_voices = 32;
    int categories = 4;  // 1 to 32, numbered from 0
    // The three masks have one bit per category.
    uint32_t evictable = 0xFFFFFFFFu;  // its voices without loop may be displaced when all voices are used
    uint32_t held = 0x3;               // set_hold(true) pauses its voices
    uint32_t once_per_frame = 0x1;     // see set_once_per_frame
};

struct SoundParams {
    int category = 0;
    float volume = 1.0f;         // 0..1, above that amplified (the result is clipped)
    float pan = 0.0f;            // -1 left .. 0 middle .. 1 right
    bool loop = false;           // play in a circle until stop()
    double start_seconds = 0.0;  // clips only; negative or non-finite values start at zero
    double speed = 1.0;          // clips and sources; see set_speed
    bool send = false;           // adds this voice to the mono send when a mix hook is installed
};

// Sound that is read while it plays, signed 16 bit, interleaved. A source belongs to one voice at a time. After play()
// the mixer calls everything below except rate() and channels() inside render(), under its lock: a source must not call
// the mixer. An exception ends the voice and is logged.
class PcmSource {
public:
    PcmSource() = default;
    virtual ~PcmSource() = default;
    PcmSource(const PcmSource&) = delete;
    PcmSource& operator=(const PcmSource&) = delete;

    virtual uint32_t rate() const = 0;      // samples per second, never changes
    virtual uint16_t channels() const = 0;  // 1 or 2, never changes
    // Writes up to `frames` frames to out and returns their number. Fewer than asked: nothing more right now.
    virtual size_t read(int16_t* out, size_t frames) = 0;
    // true: read() will never give data again (until rewind).
    virtual bool ended() const = 0;
    // Back to the start, for a loop. false: this source cannot loop.
    virtual bool rewind() = 0;

    // Frames of this source that really left through render() so far, all rounds of a loop together. The mixer reads
    // ahead, so this is less than what read() gave.
    virtual void played(uint64_t /*frames_total*/) {}
    // Once per render() in which the voice had too little although the source has not ended.
    virtual void starved() {}
};

// A WAV file that is decoded while it plays. Owns the bytes: a mapped file or a copy. Throws std::exception for bytes
// that WaveInfo::parse refuses.
class WaveStream : public PcmSource {
public:
    explicit WaveStream(std::shared_ptr<const MappedFile> file);
    explicit WaveStream(std::vector<uint8_t> bytes);

    // For seek() and info(). Not while the stream plays.
    WaveDecoder& decoder() { return decoder_; }

    uint32_t rate() const override { return decoder_.info().format.rate; }
    uint16_t channels() const override { return decoder_.channels(); }
    size_t read(int16_t* out, size_t frames) override { return decoder_.read(out, frames); }
    bool ended() const override { return decoder_.position() >= decoder_.frames(); }
    bool rewind() override {
        decoder_.rewind();
        return true;
    }

private:
    std::shared_ptr<const MappedFile> file_;
    std::vector<uint8_t> bytes_;
    WaveDecoder decoder_;  // reads from file_ or bytes_
};

class Mixer {
public:
    explicit Mixer(const MixerConfig& config = {});
    ~Mixer();
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    uint32_t rate() const { return config_.rate; }

    // Returns 0 without a sound: an empty clip, another category than 0 to categories - 1, all voices used and none to
    // displace (the oldest voice without loop in an evictable category goes), or a second start in one frame (see
    // set_once_per_frame). At or past the end, a clip loops the offset if requested, or returns 0.
    SoundHandle play(std::shared_ptr<const SoundClip> clip, const SoundParams& params = {});
    // Plays a source from where it stands. Returns 0 as above, and for a source that has already ended. A source that
    // has nothing more right now is starved: the voice stays where it is and is silent until data comes. When the
    // source ends the voice ends, or with params.loop it goes on from the start without a gap.
    SoundHandle play(std::shared_ptr<PcmSource> source, const SoundParams& params = {});
    // First `intro` once, then `then` without a gap, both under one handle; params.loop repeats only `then`. The two
    // may differ in rate and channels. Without `then` (null or already ended) it is play(intro, params).
    SoundHandle play(std::shared_ptr<PcmSource> intro, std::shared_ptr<PcmSource> then, const SoundParams& params = {});
    void stop(SoundHandle h);
    void stop_all();
    void stop_category(int category);
    // true while the sound runs (a sound without loop ends by itself).
    bool playing(SoundHandle h) const;
    size_t voice_count() const;

    void set_volume(SoundHandle h, float volume);
    void set_pan(SoundHandle h, float pan);
    // Gain per channel, replaces volume and pan of that voice until the next set_volume or set_pan. Category and master
    // volume still apply.
    void set_gains(SoundHandle h, float left, float right);
    // Changes the playback rate without moving the cursor. 1 uses the source rate, 2 plays twice as fast. Non-positive
    // and non-finite factors use 1. Other factors advance by 2^-32 to 4096 source frames per output frame.
    void set_speed(SoundHandle h, double factor);
    // A paused voice is silent and keeps its cursor and handle. A category hold can also pause it independently.
    void set_paused(SoundHandle h, bool paused);
    // How far the sound is mixed, in ms from its start; -1 if the handle is gone. A source counts from play() or from
    // the start of the current round of its loop, `then` from its own start.
    int position_ms(SoundHandle h) const;
    // Fractional frames from the start of the clip, the active stream, or the current loop round. -1 if the handle is
    // gone.
    double position_frames(SoundHandle h) const;

    void set_master_volume(float v);
    void set_category_volume(int category, float v);
    float category_volume(int category) const;

    // Pauses the voices of the held categories where they are (the game logic stands still: a menu, a map).
    void set_hold(bool hold);
    // Recording faster than 1x puts several ticks into one video frame: the same clip without loop in a category of
    // once_per_frame then starts at most once between two next_frame() calls.
    void set_once_per_frame(bool once);
    void next_frame();

    // Runs once per render under the mixer lock, even with no voices. `stereo` is the mutable interleaved sum before
    // master volume and clipping. The mono `send` is the sum of (left + right) / 2 times the larger channel gain,
    // including category volume, from voices with SoundParams::send. The buffers are valid only during the call.
    // The hook must not call this mixer or throw. Pass an empty hook to disable processing and the send.
    using MixHook = std::function<void(float* stereo, const float* send, size_t frames)>;
    void set_mix_hook(MixHook hook);

    // Mixes `frames` stereo frames (interleaved left, right) to stereo_out and advances all sounds: the callback of
    // re::sdl::AudioOutput.
    void render(int16_t* stereo_out, size_t frames);

    // Number of output values that had to be clipped to 16 bit so far.
    uint64_t clipped() const;
    // Highest level (0..32767) left and right since the last call, for a level display; resets it.
    void take_peaks(int& left, int& right);

private:
    enum class Supply : uint8_t { Ready, Starved, Ended };
    class Stream;  // a source and what was read ahead from it
    using Streams = std::vector<std::unique_ptr<Stream>>;
    struct Voice {
        SoundHandle handle = 0;
        int category = 0;
        std::shared_ptr<const SoundClip> clip;  // either this or stream
        std::unique_ptr<Stream> stream;
        uint64_t pos = 0;   // read position in source frames, fixed point 32.32; a stream: from the start of its buffer
        uint64_t step = 0;  // advance per output frame, fixed point 32.32
        double speed = 1.0;
        float volume = 1, pan = 0;
        bool loop = false;
        bool paused = false;
        bool send = false;
        bool direct = false;  // set_gains: left and right replace volume and pan
        float left = 0, right = 0;
    };
    bool has_category(int category) const { return category >= 0 && category < config_.categories; }
    Voice* find(SoundHandle h);
    const Voice* find(SoundHandle h) const;
    struct Gains {
        float left, right, send = 0.0f;
    };
    Gains gains_of(const Voice& v) const;
    void mix_frame(size_t i, float left, float right, const Gains& gain);
    uint64_t step_of(uint32_t rate, double speed) const;
    // The new voice gets a handle, or 0 when all are used. Like all functions with `gone` this runs under the lock and
    // puts the streams that are over there: the caller frees them after the lock, that may close a file or a codec.
    SoundHandle add(Voice v, const SoundParams& params, Streams& gone);
    static void take_stream(Voice& v, Streams& gone);
    template <class Match>
    void remove_voices(Match match, Streams& gone);
    // Adds the voice to mix_; false when it is over.
    bool mix_voice(Voice& v, size_t frames);
    Supply fill_stream(Voice& v, Streams& gone);
    bool mix_stream(Voice& v, size_t frames, Streams& gone);
    // render() under the lock; errors gets what the sources threw, to be logged after it.
    void render_locked(int16_t* stereo_out, size_t frames, Streams& gone, std::vector<std::string>& errors);
    void write_output(int16_t* stereo_out);

    MixerConfig config_;
    mutable Lock lock_;
    float master_ = 1.0f;
    bool hold_ = false;
    bool once_per_frame_ = false;
    std::vector<const SoundClip*> started_;  // clips started since the last next_frame()
    std::vector<float> category_volume_;
    SoundHandle next_handle_ = 1;
    std::vector<Voice> voices_;
    std::vector<float> mix_;
    MixHook mix_hook_;
    std::vector<float> send_;
    uint64_t clipped_ = 0;
    int peak_left_ = 0, peak_right_ = 0;
};

}  // namespace re
