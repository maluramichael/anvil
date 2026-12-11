// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Video of a run: raw pictures go to ffmpeg (from PATH) through a pipe, raw 16-bit stereo sound goes into a file next
// to the target, finish() puts both into the MP4 (H.264 yuv420p BT.709, AAC 192k at 48 kHz). Picture and sound advance
// only through frame(), so the video plays at real time however fast the game computes.
//
// The game keeps everything that needs its renderer or mixer: it draws the picture (captions included), renders
// samples_due() sample pairs per picture without an audio device, and bounds the run in time.
//
// Files next to <path> while recording: <path>.video.mkv, <path>.audio.s16le, <path>.ffmpeg.log. Success removes them
// (the log only when it is empty), failure keeps them. On POSIX, open() ignores SIGPIPE for the whole process.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace re {

struct VideoFormat {
    int width = 1920, height = 1080;  // size of the pictures given to frame()
    int fps = 60;
    int audio_rate = 48000;       // sample pairs per second of the game's mixer, need not divide by fps
    std::string pixels = "bgra";  // ffmpeg pix_fmt of the pictures: 4 bytes per pixel, or "rgb24"/"bgr24"
    std::string preset = "slow";  // x264
    // ffmpeg filters that make 1920x1080 out of the picture. Empty: fitted with sharp pixels, black bars where needed.
    std::string filter;
};

// Speed of the video for a run that takes seconds_at_1x: 1 up to the target length, else rounded to one decimal.
double video_tempo(double seconds_at_1x, double target_seconds = 3600.0);

// Which logic steps give a picture at that speed. Counts fractions, so the logic itself runs unchanged.
class VideoPacer {
public:
    explicit VideoPacer(double tempo = 1.0) : tempo_(tempo < 1.0 ? 1.0 : tempo) {}
    // Once per logic step: true if this step is a picture of the video.
    bool step() {
        due_ += 1.0;
        if (due_ < tempo_ - 1e-9) return false;
        due_ -= tempo_;
        return true;
    }

private:
    double tempo_;
    double due_ = 0.0;
};

// Arguments of the two ffmpeg runs, without the program name.
std::vector<std::string> video_encode_args(const VideoFormat& format, const std::string& video);
std::vector<std::string> video_mux_args(const VideoFormat& format, const std::string& video, const std::string& sound,
                                        const std::string& out);

// All paths are UTF-8. Every failure returns false and leaves the reason in error().
class VideoRecorder {
public:
    VideoRecorder() = default;
    ~VideoRecorder();  // finishes the video if that has not happened
    VideoRecorder(const VideoRecorder&) = delete;
    VideoRecorder& operator=(const VideoRecorder&) = delete;

    bool open(const std::string& path, const VideoFormat& format);
    // Sample pairs of the next picture's sound.
    std::size_t samples_due() const;
    // One picture and its sound: samples_due() interleaved stereo pairs, or nullptr for silence (pause, loading).
    bool frame(const void* picture, std::size_t bytes, const std::int16_t* sound);
    bool finish();
    long long frames() const { return frames_; }
    const std::string& error() const { return error_; }

private:
    bool start(const std::vector<std::string>& args, bool with_input);
    bool wait();  // closes the input and waits; true: ffmpeg returned 0
    bool write(const void* data, std::size_t bytes);
    bool fail(const std::string& why);

    VideoFormat format_;
    std::string path_, video_, sound_, log_, error_;
    std::FILE* pcm_ = nullptr;
    void* input_ = nullptr;    // Windows: write end of ffmpeg's standard input; POSIX: FILE* of popen
#ifdef _WIN32
    void* process_ = nullptr;
#endif
    long long frames_ = 0;
    bool open_ = false;
};

}  // namespace re
