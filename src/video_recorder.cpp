// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/video_recorder.h"

#include <cmath>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <cstdlib>
#endif

namespace re {

double video_tempo(double seconds_at_1x, double target_seconds) {
    if (!(seconds_at_1x > target_seconds) || target_seconds <= 0) return 1.0;
    return std::round(seconds_at_1x / target_seconds * 10.0) / 10.0;
}

std::vector<std::string> video_encode_args(const VideoFormat& format, const std::string& video) {
    const std::string fit = format.filter.empty()
                                ? "scale=1920:1080:force_original_aspect_ratio=decrease:flags=neighbor,"
                                  "pad=1920:1080:(ow-iw)/2:(oh-ih)/2"
                                : format.filter;
    return {"-f",
            "rawvideo",
            "-pix_fmt",
            format.pixels,
            "-s",
            std::to_string(format.width) + "x" + std::to_string(format.height),
            "-r",
            std::to_string(format.fps),
            "-i",
            "-",
            "-vf",
            fit +
                ",scale=out_color_matrix=bt709,format=yuv420p,"
                "setparams=colorspace=bt709:color_primaries=bt709:color_trc=bt709",
            "-c:v",
            "libx264",
            "-preset",
            format.preset,
            "-crf",
            "18",
            video};
}

std::vector<std::string> video_mux_args(const VideoFormat& format, const std::string& video, const std::string& sound,
                                        const std::string& out) {
    return {"-i",        video,        "-f",   "s16le", "-ar",  std::to_string(format.audio_rate),
            "-ac",       "2",          "-i",   sound,   "-c:v", "copy",
            "-c:a",      "aac",        "-b:a", "192k",  "-ar",  "48000",
            "-movflags", "+faststart", out};
}

namespace {

#ifdef _WIN32
std::wstring wide(const std::string& utf8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    std::wstring out(n > 0 ? static_cast<std::size_t>(n) : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &out[0], n);
    out.resize(out.size() - 1);
    return out;
}

std::FILE* open_file(const std::string& path) {
    return _wfopen(wide(path).c_str(), L"wb");
}
void remove_file(const std::string& path) {
    _wremove(wide(path).c_str());
}
#else
std::FILE* open_file(const std::string& path) {
    return std::fopen(path.c_str(), "wb");
}
void remove_file(const std::string& path) {
    std::remove(path.c_str());
}

std::string shell_quoted(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'')
            out += "'\\''";
        else
            out += c;
    }
    return out + "'";
}
#endif

bool file_empty(const std::string& path) {
#ifdef _WIN32
    std::FILE* f = _wfopen(wide(path).c_str(), L"rb");
#else
    std::FILE* f = std::fopen(path.c_str(), "rb");
#endif
    if (!f) return true;
    const bool empty = std::fgetc(f) == EOF;
    std::fclose(f);
    return empty;
}

std::size_t bytes_per_pixel(const std::string& pixels) {
    return pixels == "rgb24" || pixels == "bgr24" ? 3 : 4;
}

}  // namespace

#ifdef _WIN32
// CreateProcess with CREATE_NO_WINDOW, not _popen: no console window, no lost focus, no text mode.
bool VideoRecorder::start(const std::vector<std::string>& args, bool with_input) {
    std::wstring command = L"ffmpeg -y -hide_banner -nostats -loglevel error";
    for (const std::string& a : args) {
        // No argument of ours contains a quote or ends in a backslash (Windows paths cannot contain quotes).
        const std::wstring w = wide(a);
        command += w.find_first_of(L" \t") == std::wstring::npos ? L" " + w : L" \"" + w + L"\"";
    }
    SECURITY_ATTRIBUTES inherit = {sizeof(inherit), nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (with_input) {
        if (!CreatePipe(&read, &write, &inherit, 1 << 22)) return false;
        SetHandleInformation(write, HANDLE_FLAG_INHERIT, 0);  // else ffmpeg never sees the end of its input
    }
    const HANDLE log = CreateFileW(wide(log_).c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                   OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = read;
    si.hStdOutput = si.hStdError = log == INVALID_HANDLE_VALUE ? nullptr : log;
    PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(nullptr, &command[0], nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi);
    if (read) CloseHandle(read);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!ok) {
        if (write) CloseHandle(write);
        return false;
    }
    CloseHandle(pi.hThread);
    input_ = write;
    process_ = pi.hProcess;
    return true;
}

bool VideoRecorder::wait() {
    if (input_) CloseHandle(input_);
    input_ = nullptr;
    if (!process_) return false;
    DWORD code = 1;
    WaitForSingleObject(process_, INFINITE);
    GetExitCodeProcess(process_, &code);
    CloseHandle(process_);
    process_ = nullptr;
    return code == 0;
}

bool VideoRecorder::write(const void* data, std::size_t bytes) {
    const char* from = static_cast<const char*>(data);
    while (bytes > 0) {
        DWORD done = 0;
        if (!WriteFile(input_, from, static_cast<DWORD>(bytes), &done, nullptr)) return false;
        from += done;
        bytes -= done;
    }
    return true;
}
#else
bool VideoRecorder::start(const std::vector<std::string>& args, bool) {
    std::string command = "ffmpeg -y -hide_banner -nostats -loglevel error";
    for (const std::string& a : args) command += " " + shell_quoted(a);
    command += " 2>>" + shell_quoted(log_);
    input_ = popen(command.c_str(), "w");
    return input_ != nullptr;
}

bool VideoRecorder::wait() {
    if (!input_) return false;
    const bool ok = pclose(static_cast<std::FILE*>(input_)) == 0;
    input_ = nullptr;
    return ok;
}

bool VideoRecorder::write(const void* data, std::size_t bytes) {
    return std::fwrite(data, 1, bytes, static_cast<std::FILE*>(input_)) == bytes;
}
#endif

VideoRecorder::~VideoRecorder() {
    if (open_) finish();
}

bool VideoRecorder::fail(const std::string& why) {
    error_ = why + " (" + path_ + ", messages of ffmpeg in " + log_ + ")";
    open_ = false;
    wait();
    if (pcm_) std::fclose(pcm_);
    pcm_ = nullptr;
    return false;
}

bool VideoRecorder::open(const std::string& path, const VideoFormat& format) {
    if (open_) {
        error_ = "recording already open";  // the running one goes on
        return false;
    }
    format_ = format;
    path_ = path;
    video_ = path + ".video.mkv";  // mkv stays readable after an abort
    sound_ = path + ".audio.s16le";
    log_ = path + ".ffmpeg.log";
    error_.clear();
    frames_ = 0;
    if (format.width <= 0 || format.height <= 0 || format.fps <= 0 || format.audio_rate <= 0)
        return fail("invalid video format");
#ifndef _WIN32
    // popen succeeds without ffmpeg, and a write into a dead pipe would kill the game.
    if (std::system("ffmpeg -version >/dev/null 2>&1") != 0) return fail("ffmpeg not found in PATH");
    std::signal(SIGPIPE, SIG_IGN);
#endif
    remove_file(log_);
    pcm_ = open_file(sound_);
    if (!pcm_) return fail("cannot create the sound file");
    if (!start(video_encode_args(format_, video_), true)) return fail("ffmpeg does not start (in PATH?)");
    open_ = true;
    return true;
}

std::size_t VideoRecorder::samples_due() const {
    if (format_.fps <= 0) return 0;
    const long long rate = format_.audio_rate, fps = format_.fps;
    return static_cast<std::size_t>((frames_ + 1) * rate / fps - frames_ * rate / fps);
}

bool VideoRecorder::frame(const void* picture, std::size_t bytes, const std::int16_t* sound) {
    if (!open_) return false;
    const std::size_t expected = static_cast<std::size_t>(format_.width) * static_cast<std::size_t>(format_.height) *
                                 bytes_per_pixel(format_.pixels);
    if (!picture || bytes != expected) return fail("picture size differs from the video format");
    const std::size_t values = samples_due() * 2;
    std::vector<std::int16_t> silence;
    if (!sound) {
        silence.assign(values, 0);
        sound = silence.data();
    }
    if (std::fwrite(sound, sizeof(std::int16_t), values, pcm_) != values) return fail("sound not written (disk full?)");
    if (!write(picture, bytes)) return fail("ffmpeg takes no more pictures");
    ++frames_;
    return true;
}

bool VideoRecorder::finish() {
    if (!open_) return false;
    open_ = false;
    const bool sound_ok = std::fclose(pcm_) == 0;
    pcm_ = nullptr;
    if (!wait()) return fail("ffmpeg failed on the pictures");
    if (!sound_ok) return fail("sound not written (disk full?)");
    if (frames_ == 0) return fail("no picture recorded");
    if (!start(video_mux_args(format_, video_, sound_, path_), false) || !wait())
        return fail("ffmpeg failed to join picture and sound");
    remove_file(video_);
    remove_file(sound_);
    if (file_empty(log_)) remove_file(log_);
    return true;
}

}  // namespace re
