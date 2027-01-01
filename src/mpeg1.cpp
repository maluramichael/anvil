// SPDX-License-Identifier: Apache-2.0
#include "re/mpeg1.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "pl_mpeg.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace re {
namespace {

constexpr size_t max_film_bytes = 64 * 1024 * 1024;
constexpr int64_t pts_period = int64_t{1} << 33;

[[noreturn]] void invalid() {
    throw std::runtime_error("MPEG-1: invalid or unsupported program stream");
}

struct Track {
    std::vector<uint8_t> bytes;
    int64_t first_pts = -1;
    double start = 0;
    size_t read_pos = 0;
};

uint16_t be16(const uint8_t* bytes) {
    return static_cast<uint16_t>((bytes[0] << 8) | bytes[1]);
}

int64_t timestamp(const uint8_t* bytes) {
    if ((bytes[0] & bytes[2] & bytes[4] & 1) == 0) invalid();
    const auto high = static_cast<int64_t>((bytes[0] >> 1) & 7);
    return (high << 30) | (int64_t{be16(bytes + 1) >> 1} << 15) | (be16(bytes + 3) >> 1);
}

void append_pes(Track& track, ByteView packet) {
    size_t pos = 0;
    while (pos < packet.size && packet.data[pos] == 0xff) ++pos;
    if (pos == packet.size) invalid();
    if ((packet.data[pos] & 0xc0) == 0x40) pos += 2;  // P-STD buffer scale and size
    if (pos >= packet.size) invalid();

    const unsigned marker = packet.data[pos] >> 4;
    if (marker == 2 || marker == 3) {
        const size_t count = marker == 3 ? 10 : 5;
        if (count > packet.size - pos) invalid();
        const int64_t pts = timestamp(packet.data + pos);
        if (track.first_pts < 0) track.first_pts = pts;
        pos += count;
    } else {
        if (packet.data[pos] != 0x0f) invalid();
        ++pos;
    }
    track.bytes.insert(track.bytes.end(), packet.data + pos, packet.end());
}

void split_program(ByteView film, Track& video, Track& audio) {
    if (!film.data || film.size < 12 || film.size > max_film_bytes || film.read<uint32_t>(0) != 0xba010000) invalid();
    size_t pos = 0;
    while (pos < film.size) {
        // VCD sectors can have zero padding outside the packet.
        while (film.size - pos >= 3 && film.data[pos] == 0 && (film.data[pos + 1] != 0 || film.data[pos + 2] != 1)) {
            ++pos;
        }
        if (std::all_of(film.data + pos, film.data + film.size, [](uint8_t byte) { return byte == 0; })) break;
        if (film.size - pos < 4 || film.data[pos] != 0 || film.data[pos + 1] != 0 || film.data[pos + 2] != 1) invalid();

        const unsigned code = film.data[pos + 3];
        if (code == 0xba) {
            if (film.size - pos < 12 || (film.data[pos + 4] >> 4) != 2) invalid();
            pos += 12;
        } else if (code == 0xb9) {
            pos += 4;
        } else {
            if (film.size - pos < 6) invalid();
            const size_t size = be16(film.data + pos + 4);
            pos += 6;
            if (size > film.size - pos) invalid();
            const ByteView packet = film.sub(pos, size);
            switch (code) {
                case 0xe0:
                    append_pes(video, packet);
                    break;
                case 0xc0:
                    append_pes(audio, packet);
                    break;
                case 0xbb:  // system header
                case 0xbe:  // padding
                    break;
                default:
                    invalid();
            }
            pos += size;
        }
    }

    if (video.first_pts >= 0 && audio.first_pts >= 0) {
        int64_t delta = audio.first_pts - video.first_pts;
        if (delta > pts_period / 2) delta -= pts_period;
        if (delta < -pts_period / 2) delta += pts_period;
        audio.start = static_cast<double>(std::max(int64_t{0}, delta)) / 90000.0;
        video.start = static_cast<double>(std::max(int64_t{0}, -delta)) / 90000.0;
    }
}

void check_video(const std::vector<uint8_t>& bytes) {
    // pl_mpeg allocates from the first sequence header and retains its dimensions
    // and rate. Check them before opening and reject changes within the track.
    uint32_t sequence = 0;
    bool picture = false;
    bool slice = false;
    for (size_t pos = 0; pos + 4 <= bytes.size(); ++pos) {
        if (bytes[pos] != 0 || bytes[pos + 1] != 0 || bytes[pos + 2] != 1) continue;
        const auto code = bytes[pos + 3];
        const size_t left = bytes.size() - pos - 4;
        if (code == 0xb5) invalid();  // MPEG-2 extension
        if (code == 0xb3) {
            if (left < 8) invalid();
            const auto* header = bytes.data() + pos + 4;
            const unsigned width = (header[0] << 4) | (header[1] >> 4);
            const unsigned height = ((header[1] & 15) << 8) | header[2];
            const unsigned rate = header[3] & 15;
            const unsigned aspect = header[3] >> 4;
            if (width == 0 || height == 0 || rate == 0 || rate > 8 || aspect == 0 || aspect == 15) invalid();
            const uint32_t format = (width << 20) | (height << 8) | header[3];
            if (sequence != 0 && sequence != format) invalid();
            sequence = format;
            size_t header_size = 8;
            if (header[7] & 2) header_size += 64;
            if (left < header_size) invalid();
            if (header[header_size - 1] & 1) header_size += 64;
            if (left < header_size) invalid();
            pos += header_size;
        } else if (code == 0x00) {
            if (!sequence || left < 4 || (picture && !slice)) invalid();
            const unsigned type = (bytes[pos + 5] >> 3) & 7;
            if (type < 1 || type > 3 || (!picture && type != 1)) invalid();
            picture = true;
            slice = false;
        } else if (code <= 0xaf) {
            if (!picture || left == 0) invalid();
            slice = true;
        }
        pos += 3;
    }
    if (!picture || !slice) invalid();
}

void check_audio(const std::vector<uint8_t>& bytes) {
    constexpr std::array<int, 15> bitrates = {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384};
    constexpr std::array<int, 3> rates = {44100, 48000, 32000};
    unsigned format = 0;
    for (size_t pos = 0; pos < bytes.size();) {
        if (bytes.size() - pos < 4) invalid();
        const auto* header = bytes.data() + pos;
        const unsigned bitrate = header[2] >> 4;
        const unsigned rate = (header[2] >> 2) & 3;
        if (header[0] != 0xff || (header[1] & 0xfe) != 0xfc || !bitrate || bitrate >= bitrates.size() ||
            rate >= rates.size()) {
            invalid();
        }
        const unsigned current = ((header[2] & 0xfc) << 8) | (header[3] & 0xc0);
        if (format && format != current) invalid();  // pl_mpeg requires constant bitrate, rate and mode
        format = current;
        const size_t size = 144000 * bitrates[bitrate] / rates[rate] + ((header[2] >> 1) & 1);
        if (size > bytes.size() - pos) invalid();
        pos += size;
    }
}

void load_video(plm_buffer_t* buffer, void* context) {
    auto& track = *static_cast<Track*>(context);
    constexpr size_t chunk = 64 * 1024;
    const size_t count = std::min(chunk, track.bytes.size() - track.read_pos);
    if (count != 0) {
        plm_buffer_write(buffer, track.bytes.data() + track.read_pos, count);
        track.read_pos += count;
    } else {
        plm_buffer_signal_end(buffer);
    }
}

plm_frame_t* next_picture(plm_video_t* decoder) {
    if (auto* frame = plm_video_decode(decoder)) return frame;
    // The pinned pl_mpeg flushes a held reference after I/P pictures only.
    // If the bitstream ends on a B picture, the later I/P is still held.
    if (plm_video_has_ended(decoder) && decoder->has_reference_frame &&
        decoder->picture_type == PLM_VIDEO_PICTURE_TYPE_B) {
        decoder->has_reference_frame = 0;
        decoder->frame_backward.time = plm_video_get_time(decoder);
        return &decoder->frame_backward;
    }
    return nullptr;
}

}  // namespace

struct Mpeg1Decoder::State {
    Track video;
    Track audio;
    std::unique_ptr<plm_video_t, decltype(&plm_video_destroy)> video_decoder{nullptr, plm_video_destroy};
    std::unique_ptr<plm_audio_t, decltype(&plm_audio_destroy)> audio_decoder{nullptr, plm_audio_destroy};
    std::vector<uint8_t> rgba;
    std::array<int16_t, 2 * PLM_AUDIO_SAMPLES_PER_FRAME> pcm{};
    int stride = 0;
};

Mpeg1Decoder::Mpeg1Decoder(ByteView film) : state_(new State) {
    split_program(film, state_->video, state_->audio);
    check_video(state_->video.bytes);
    check_audio(state_->audio.bytes);

    // pl_mpeg looks ahead for the largest possible sequence header, even for
    // a short actual header. Zero padding also lets it see a final start code.
    state_->video.bytes.resize(state_->video.bytes.size() + 136, 0);
    rewind();
    state_->stride = ((width() + 1) & ~1) * 4;
    state_->rgba.resize(static_cast<size_t>(state_->stride) * ((height() + 1) & ~1), 255);
}

Mpeg1Decoder::~Mpeg1Decoder() = default;

int Mpeg1Decoder::width() const {
    return plm_video_get_width(state_->video_decoder.get());
}
int Mpeg1Decoder::height() const {
    return plm_video_get_height(state_->video_decoder.get());
}
double Mpeg1Decoder::frame_rate() const {
    return plm_video_get_framerate(state_->video_decoder.get());
}
int Mpeg1Decoder::sample_rate() const {
    return state_->audio_decoder ? plm_audio_get_samplerate(state_->audio_decoder.get()) : 0;
}

void Mpeg1Decoder::rewind() {
    state_->video.read_pos = 0;
    auto* video_buffer = plm_buffer_create_with_capacity(64 * 1024);
    plm_buffer_set_load_callback(video_buffer, load_video, &state_->video);
    state_->video_decoder.reset(plm_video_create_with_buffer(video_buffer, 1));
    if (!plm_video_has_header(state_->video_decoder.get())) invalid();
    if (!state_->audio.bytes.empty()) {
        auto& bytes = state_->audio.bytes;
        auto* audio_buffer = plm_buffer_create_with_memory(bytes.data(), bytes.size(), 0);
        state_->audio_decoder.reset(plm_audio_create_with_buffer(audio_buffer, 1));
        if (!plm_audio_has_header(state_->audio_decoder.get())) invalid();
    }
}

bool Mpeg1Decoder::next_frame(Mpeg1Picture& picture) {
    picture = {};
    auto* decoded = next_picture(state_->video_decoder.get());
    if (!decoded) return false;

    // The converter writes 2 x 2 blocks. The padded planes also contain the
    // extra row or column for odd sizes, which the caller crops to width/height.
    auto padded = *decoded;
    padded.width = (decoded->width + 1) & ~1u;
    padded.height = (decoded->height + 1) & ~1u;
    plm_frame_to_rgba(&padded, state_->rgba.data(), state_->stride);
    picture = {state_->rgba.data(), state_->stride, state_->video.start + decoded->time};
    return true;
}

bool Mpeg1Decoder::next_audio(Mpeg1Pcm& pcm) {
    pcm = {};
    if (!state_->audio_decoder) return false;
    const auto* decoded = plm_audio_decode(state_->audio_decoder.get());
    if (!decoded) return false;

    for (size_t i = 0; i < state_->pcm.size(); ++i) {
        const float sample = decoded->interleaved[i] * 32768.0f;
        const float clipped = std::max(-32768.0f, std::min(sample, 32767.0f));
        state_->pcm[i] = static_cast<int16_t>(std::round(clipped));
    }
    pcm = {state_->pcm.data(), decoded->count, state_->audio.start + decoded->time};
    return true;
}

}  // namespace re
