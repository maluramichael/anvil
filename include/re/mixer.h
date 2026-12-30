// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Software mixer: many sounds at the same time, each with volume, pan, loop and its own sample rate, summed in float
// and mixed to 16 bit stereo at the output rate (linear interpolation, linear balance, clipped). Every voice belongs
// to a category with its own volume; what a category means belongs to the game. It needs no device:
// re::sdl::AudioOutput or the game's own output pulls render(), tests mix into a buffer. All public calls are thread
// safe. Link anvil::audio.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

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
    float volume = 1.0f;  // 0..1, above that amplified (the result is clipped)
    float pan = 0.0f;     // -1 left .. 0 middle .. 1 right
    bool loop = false;    // play in a circle until stop()
};

class Mixer {
public:
    explicit Mixer(const MixerConfig& config = {});
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    uint32_t rate() const { return config_.rate; }

    // Returns 0 without a sound: an empty clip, another category than 0 to categories - 1, all voices used and none to
    // displace (the oldest voice without loop in an evictable category goes), or a second start in one frame (see
    // set_once_per_frame).
    SoundHandle play(std::shared_ptr<const SoundClip> clip, const SoundParams& params = {});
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
    // How far the sound is mixed, in ms from its start; -1 if the handle is gone.
    int position_ms(SoundHandle h) const;

    void set_master_volume(float v);
    void set_category_volume(int category, float v);
    float category_volume(int category) const;

    // Pauses the voices of the held categories where they are (the game logic stands still: a menu, a map).
    void set_hold(bool hold);
    // Recording faster than 1x puts several ticks into one video frame: the same clip without loop in a category of
    // once_per_frame then starts at most once between two next_frame() calls.
    void set_once_per_frame(bool once);
    void next_frame();

    // Mixes `frames` stereo frames (interleaved left, right) to stereo_out and advances all sounds: the callback of
    // re::sdl::AudioOutput.
    void render(int16_t* stereo_out, size_t frames);

    // Number of output values that had to be clipped to 16 bit so far.
    uint64_t clipped() const;
    // Highest level (0..32767) left and right since the last call, for a level display; resets it.
    void take_peaks(int& left, int& right);

private:
    struct Voice {
        SoundHandle handle = 0;
        int category = 0;
        std::shared_ptr<const SoundClip> clip;
        uint64_t pos = 0;   // read position in source frames, fixed point 32.32
        uint64_t step = 0;  // advance per output frame, fixed point 32.32
        float volume = 1, pan = 0;
        bool loop = false;
        bool direct = false;  // set_gains: left and right replace volume and pan
        float left = 0, right = 0;
    };
    bool has_category(int category) const { return category >= 0 && category < config_.categories; }
    Voice* find(SoundHandle h);
    const Voice* find(SoundHandle h) const;
    // Adds the voice to mix_; false when it is over.
    bool mix_voice(Voice& v, size_t frames);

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
    uint64_t clipped_ = 0;
    int peak_left_ = 0, peak_right_ = 0;
};

}  // namespace re
