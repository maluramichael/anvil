// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Video recorder: tempo, pacing, ffmpeg arguments, and a few synthetic pictures through ffmpeg (skipped without it).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "re/test.h"
#include "re/video_recorder.h"

using re::test::check;

namespace {

bool has(const std::vector<std::string>& args, const std::string& part) {
    return std::any_of(args.begin(), args.end(),
                       [&](const std::string& a) { return a.find(part) != std::string::npos; });
}

bool exists(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f) std::fclose(f);
    return f != nullptr;
}

bool contains(const std::string& path, const std::string& part) {
    std::ifstream file(path);
    return std::string(std::istreambuf_iterator<char>(file), {}).find(part) != std::string::npos;
}

}  // namespace

RE_TEST(video_tempo_and_pacer) {
    check(re::video_tempo(50 * 60) == 1.0, "50 minutes stay at 1x");
    check(re::video_tempo(152.5 * 60) == 2.5, "152.5 minutes become 2.5x");
    check(re::video_tempo(84.6 * 60) == 1.4, "84.6 minutes become 1.4x");
    re::VideoPacer normal, fast(2.5);
    int a = 0, b = 0;
    for (int i = 0; i < 100; ++i) {
        a += normal.step() ? 1 : 0;
        b += fast.step() ? 1 : 0;
    }
    check(a == 100, "1x: every step is a picture");
    check(b == 40, "2.5x: 40 pictures from 100 steps (" + std::to_string(b) + ")");
}

RE_TEST(video_arguments) {
    re::VideoFormat f;
    const auto encode = re::video_encode_args(f, "v.nut");
    check(has(encode, "pad=1920:1080") && has(encode, "out_color_matrix=bt709") && has(encode, "color_trc=bt709"),
          "fitted into 1920x1080 and BT.709");
    check(has(encode, "slow") && encode.back() == "v.nut", "preset and target");
    f.filter = "scale=1920:1080:flags=area";
    const auto own = re::video_encode_args(f, "v.nut");
    check(has(own, "flags=area,scale=out_color_matrix=bt709") && !has(own, "pad="), "own filter, still BT.709");
    f.audio_rate = 44100;
    const auto mux = re::video_mux_args(f, "v.nut", "a.s16le", "out.mp4");
    check(has(mux, "44100") && has(mux, "48000") && has(mux, "copy") && mux.back() == "out.mp4", "second run");
}

RE_TEST(video_records_synthetic_pictures) {
    re::VideoRecorder rec;
    re::VideoFormat f;
    f.width = 64;
    f.height = 48;
    f.fps = 30;
    f.audio_rate = 32000;  // does not divide by 30
    f.preset = "ultrafast";
    if (std::system("ffmpeg -loglevel quiet -f lavfi -i nullsrc=d=0.1 -f null -") != 0) {
        std::puts("video_records_synthetic_pictures: skipped, no ffmpeg");
        return;
    }
    const std::string path = "anvil video test.mp4";  // with spaces: quoting
    check(rec.open(path, f), "open: " + rec.error());
    const std::vector<unsigned char> picture(64u * 48u * 4u, 0x80);
    check(!rec.open(path, f), "a second open is refused and the recording goes on");
    std::size_t samples = 0;
    for (int i = 0; i < 30; ++i) {
        samples += rec.samples_due();
        const std::vector<std::int16_t> sound(rec.samples_due() * 2, 100);
        check(rec.frame(picture.data(), picture.size(), i % 2 ? sound.data() : nullptr), "frame: " + rec.error());
    }
    check(samples == 32000, "one second of sound for one second of pictures (" + std::to_string(samples) + ")");
    check(rec.finish(), "finish: " + rec.error());
    check(rec.frames() == 30 && exists(path), "video written");
    check(!exists(path + ".video.nut") && !exists(path + ".audio.s16le"), "intermediate files removed");
    // Picture 29 of 30 per second starts at 0.966667 s, not at the 0.967 of a millisecond clock.
    const std::string times = "anvil video times.txt";
    check(std::system(("ffprobe -v error -select_streams v -show_entries packet=pts_time -of csv=p=0 \"" + path +
                       "\" > \"" + times + "\"")
                          .c_str()) == 0,
          "ffprobe");
    check(contains(times, "0.966667"), "exact picture times");
    std::remove(times.c_str());
    std::remove(path.c_str());

    check(rec.open(path, f), "open again: " + rec.error());
    check(!rec.frame(picture.data(), 4, nullptr) && !rec.error().empty(), "wrong picture size is refused");
    check(!rec.finish(), "a failed recording does not finish");
    std::remove((path + ".video.nut").c_str());
    std::remove((path + ".audio.s16le").c_str());
    std::remove((path + ".ffmpeg.log").c_str());
}
