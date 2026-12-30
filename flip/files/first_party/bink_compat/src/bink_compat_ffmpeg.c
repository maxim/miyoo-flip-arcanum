// Flip: Bink 1 via the optional LGPL FFmpeg libraries. libavformat's
// dependencies include avcodec and avutil, so one handle owns all three.
#include "bink_ffmpeg.h"

#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>

enum {
    INPUT_POLL_MS = 5,
    AUDIO_STALL_MS = 1000,
};

#define FF_FUNCTIONS(X) \
    X(avformat_open_input) \
    X(avformat_close_input) \
    X(av_read_frame) \
    X(avcodec_find_decoder) \
    X(avcodec_alloc_context3) \
    X(avcodec_parameters_to_context) \
    X(avcodec_open2) \
    X(avcodec_send_packet) \
    X(avcodec_receive_frame) \
    X(avcodec_free_context) \
    X(av_frame_alloc) \
    X(av_frame_free) \
    X(av_packet_alloc) \
    X(av_packet_unref) \
    X(av_packet_free)

struct BinkPlayer {
    void* library;
#define DECLARE(name) __typeof__(&name) name;
    FF_FUNCTIONS(DECLARE)
#undef DECLARE

    AVFormatContext* input;
    AVCodecContext* video;
    AVCodecContext* audio;
    AVPacket* packet;
    AVFrame* frame;
    int track;
    int64_t frames;
    double frame_ms;

    SDL_AudioStream* stream;
    int64_t samples;
    int64_t played;
    Uint64 last_tick;
};

static bool load_ffmpeg(BinkPlayer* player)
{
    player->library = dlopen("libavformat.so." AV_STRINGIFY(LIBAVFORMAT_VERSION_MAJOR), RTLD_NOW | RTLD_LOCAL);
    if (!player->library) {
        return false;
    }

#define LOAD(name) \
    player->name = dlsym(player->library, #name); \
    if (!player->name) return false;
    FF_FUNCTIONS(LOAD)
#undef LOAD
    return true;
}

void bink_close(BinkPlayer* player)
{
    if (player->stream) {
        SDL_DestroyAudioStream(player->stream);
    }
    if (player->input) {
        player->av_frame_free(&player->frame);
        player->av_packet_free(&player->packet);
        player->avcodec_free_context(&player->video);
        player->avcodec_free_context(&player->audio);
        player->avformat_close_input(&player->input);
    }
    if (player->library) {
        dlclose(player->library);
    }
    SDL_free(player);
}

static AVCodecContext* open_decoder(BinkPlayer* player, int index)
{
    AVCodecParameters* params = player->input->streams[index]->codecpar;
    const AVCodec* codec = player->avcodec_find_decoder(params->codec_id);
    if (!codec) {
        return NULL;
    }

    AVCodecContext* decoder = player->avcodec_alloc_context3(codec);
    if (!decoder || player->avcodec_parameters_to_context(decoder, params) < 0
        || player->avcodec_open2(decoder, codec, NULL) < 0) {
        player->avcodec_free_context(&decoder);
        return NULL;
    }
    return decoder;
}

static bool open_movie(BinkPlayer* player, const char* path, int track)
{
    if (!load_ffmpeg(player) || player->avformat_open_input(&player->input, path, NULL, NULL) < 0) {
        return false;
    }

    // Bink always puts video first, followed by the alternate soundtracks.
    AVFormatContext* input = player->input;
    if (!input->nb_streams || input->streams[0]->codecpar->codec_id != AV_CODEC_ID_BINKVIDEO) {
        return false;
    }

    player->video = open_decoder(player, 0);
    player->frame = player->av_frame_alloc();
    player->packet = player->av_packet_alloc();
    player->frame_ms = 1000.0 * av_q2d(input->streams[0]->time_base);
    if (!player->video || !player->frame || !player->packet
        || !(player->frame_ms > 0 && player->frame_ms <= 1000)) {
        return false;
    }

    if (input->nb_streams > 1) {
        player->track = (unsigned)track < input->nb_streams - 1 ? track + 1 : 1;
        player->audio = open_decoder(player, player->track);
        if (!player->audio || player->audio->sample_rate <= 0) {
            return false;
        }

        // All ten movies use Bink RDFT, decoded as packed floats.
        // SDL handles any rate conversion. Without a device, play silently.
        SDL_AudioSpec spec = {
            .format = SDL_AUDIO_F32,
            .channels = player->audio->ch_layout.nb_channels,
            .freq = player->audio->sample_rate,
        };
        player->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    }
    return true;
}

BinkPlayer* bink_open(const char* path, int track)
{
    BinkPlayer* player = SDL_calloc(1, sizeof(*player));
    if (player && !open_movie(player, path, track)) {
        bink_close(player);
        return NULL;
    }
    return player;
}

// One Bink packet can contain many blocks. Preserve all of them, except
// padding in the last block (the packet starts with the exact PCM16 size).
static bool queue_audio(BinkPlayer* player)
{
    AVPacket* packet = player->packet;
    int channels = player->audio->ch_layout.nb_channels;
    if (packet->size < 4 || channels <= 0 || player->avcodec_send_packet(player->audio, packet) < 0) {
        return false;
    }

    Uint32 bytes;
    SDL_memcpy(&bytes, packet->data, sizeof(bytes));
    Uint32 remaining = SDL_Swap32LE(bytes) / (channels * sizeof(int16_t));

    AVFrame* frame = player->frame;
    int result;
    while ((result = player->avcodec_receive_frame(player->audio, frame)) == 0) {
        if (frame->format != AV_SAMPLE_FMT_FLT || frame->ch_layout.nb_channels != channels) {
            return false;
        }

        int count = SDL_min((Uint32)frame->nb_samples, remaining);
        if (!SDL_PutAudioStreamData(player->stream, frame->data[0], count * channels * sizeof(float))) {
            return false;
        }

        player->samples += count;
        remaining -= count;
    }
    return result == AVERROR(EAGAIN) && remaining == 0;
}

// Bink preloads about 780 ms of sound. Pace pictures by the samples SDL
// actually consumed, not the wall clock: the two can drift over minutes.
static double elapsed_ms(BinkPlayer* player)
{
    Uint64 now = SDL_GetTicks();
    if (!player->stream) {
        return now - player->last_tick;
    }

    int queued = SDL_GetAudioStreamQueued(player->stream);
    if (queued < 0) {
        return -1;
    }
    int sample_size = player->audio->ch_layout.nb_channels * sizeof(float);
    int64_t played = player->samples - queued / sample_size;
    if (played != player->played) {
        player->played = played;
        player->last_tick = now;
    }

    // Don't hang on a stalled device or a truncated soundtrack.
    if (now - player->last_tick > AUDIO_STALL_MS) {
        return -1;
    }
    return 1000.0 * played / player->audio->sample_rate;
}

static double wait_for(BinkPlayer* player, double target, bool (*cancel)(void))
{
    for (;;) {
        double now = elapsed_ms(player);
        if (cancel() || now < 0) {
            return -1;
        }
        if (now >= target) {
            return now;
        }
        SDL_Delay(INPUT_POLL_MS);
    }
}

static bool read_picture(BinkPlayer* player, bool (*cancel)(void))
{
    AVPacket* packet = player->packet;
    AVFrame* frame = player->frame;
    int result;
    while ((result = player->av_read_frame(player->input, packet)) == 0) {
        bool video = packet->stream_index == 0;
        if (video) {
            // Even late pictures must be decoded as references for the next.
            if (player->avcodec_send_packet(player->video, packet) < 0
                || player->avcodec_receive_frame(player->video, frame) < 0
                || frame->format != AV_PIX_FMT_YUV420P) {
                return false;
            }
        } else if (player->stream && packet->stream_index == player->track && !queue_audio(player)) {
            return false;
        }

        player->av_packet_unref(packet);
        if (video) {
            return true;
        }
    }

    if (result == AVERROR_EOF && player->frames) {
        double end = player->frames * player->frame_ms;
        if (player->stream) {
            SDL_FlushAudioStream(player->stream);
            end = 1000.0 * player->samples / player->audio->sample_rate;
        }
        wait_for(player, end, cancel);
    }
    return false;
}

bool bink_next(BinkPlayer* player, BinkFrame* picture, bool (*cancel)(void))
{
    while (read_picture(player, cancel)) {
        if (!player->frames) {
            player->last_tick = SDL_GetTicks();
            if (player->stream && !SDL_ResumeAudioStreamDevice(player->stream)) {
                return false;
            }
        }

        double target = player->frames++ * player->frame_ms;
        double now = wait_for(player, target, cancel);
        if (now < 0) {
            return false;
        }
        if (now < target + player->frame_ms) {
            AVFrame* frame = player->frame;
            *picture = (BinkFrame){ frame->width, frame->height, frame->data, frame->linesize, target };
            return true;
        }
    }
    return false;
}
