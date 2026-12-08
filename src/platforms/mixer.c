/*
 * mixer.c - the audio every backend shares: sample voices over a music
 * generator, mixed to 16 bit mono at MIXER_RATE.
 *
 * The original drove one waveOut voice (0x402ec7 stops the current sample
 * before it starts another), so a new sample replaces the current one:
 * that is voice 0. Time Gate mixes ten channels (TG320.EX_ 0x451c20), each
 * with its own volume; they are voices 0..MIXER_VOICES - 1. The
 * music comes from the AdLib renderer (music.c), or from CD audio: a track
 * of the disc image, or a ripped track beside the data. A track may be an
 * Ogg Vorbis file (the GOG release of Alone in the Dark 3) or an MP3 file
 * (the GOG release of Alone in the Dark), decoded here a block at a time.
 *
 * Replaces sound_init (0x402d9b), the sample playback fed from
 * g_cache_sample (0x444a98) and cdaudio_init (0x401010), which drove a
 * physical drive through mciSendStringA.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "cdimage.h"
#include "platform.h"
#include "platforms/backend.h"
#include "platforms/mp3.h"
#include "platforms/mutex.h"
#include "platforms/vorbis.h"

static aitd_mutex s_lock = AITD_MUTEX_INIT;

struct voice {
    u8 *data;               /* 8 bit unsigned */
    u32 size;
    u32 step;               /* 16.16 source samples per output sample */
    u64 pos;                /* 16.16 */
    int loops;              /* plays left, 0 = forever */
    int volume;             /* 0..MIXER_VOLUME_MAX */
    int active;
};

static struct voice s_voices[MIXER_VOICES];
static void (*s_music_render)(short *out, int frames, int rate);
static void (*s_midi_render)(short *out, int frames);

/* CD audio: a disc image track or a ripped WAV file, 16 bit stereo at
 * 44.1 kHz, read from disk a block at a time (a track held whole would
 * take up to 80 MB, more than the handhelds have). */
#define CD_BLOCK 4096                   /* stereo frames per read */

static FILE *s_cd_file;
static long s_cd_start;                 /* byte offset of the first frame */
static u32 s_cd_frames, s_cd_pos;       /* length and position, in frames */
static int s_cd_swap;                   /* big-endian samples */
static short s_cd_block[CD_BLOCK * 2];
static u32 s_cd_block_at, s_cd_block_len;   /* frames held in s_cd_block */

/* Or an Ogg Vorbis or MP3 track, decoded into s_cd_block. Its own rate is
 * stepped to the mixer's exactly: each output frame adds the track's rate
 * to a counter of MIXER_RATE parts, so a 48 kHz file does not drift. */
static stb_vorbis *s_ogg;
static FILE *s_mp3;
static mp3dec_t s_mp3_dec;
static u8 s_mp3_buf[16384];             /* the file, read ahead */
static size_t s_mp3_len;                /* bytes held in s_mp3_buf */
static int s_dec_channels;              /* 1 or 2, as decoded */
static u32 s_dec_rate;                  /* the file's frames per second */
static u32 s_dec_at;                    /* frame within the decoded block */
static u32 s_dec_part;                  /* MIXER_RATE parts of the next frame */
static int s_dec_ended;

static int s_audio_open;

static void cd_render(short *out, int frames, int rate);
static void decoded_render(short *out, int frames, int rate);

/* Slow hosts (the PSP) render the music generator at a fraction of the
 * output rate and repeat each sample; an emulated OPL at 44.1 kHz takes
 * more CPU than they have. CD audio always plays at its own rate. */
#ifndef MIXER_MUSIC_DIVISOR
#define MIXER_MUSIC_DIVISOR 1
#endif

static void music_render(short *out, int frames)
{
#if MIXER_MUSIC_DIVISOR > 1
    if (s_music_render != cd_render && s_music_render != decoded_render) {
        static short low[4096];
        int n = frames / MIXER_MUSIC_DIVISOR, i;

        if (n <= (int)(sizeof(low) / sizeof(low[0])) && n * MIXER_MUSIC_DIVISOR == frames) {
            s_music_render(low, n, MIXER_RATE / MIXER_MUSIC_DIVISOR);
            for (i = frames - 1; i >= 0; i--) {
                out[i] = low[i / MIXER_MUSIC_DIVISOR];
            }
            return;
        }
    }
#endif
    s_music_render(out, frames, MIXER_RATE);
}

void mixer_render(short *out, int frames)
{
    int i, v;

    aitd_mutex_lock(&s_lock);
    if (s_music_render != NULL) {
        music_render(out, frames);
    } else {
        memset(out, 0, (size_t)frames * sizeof(short));
    }
    if (s_midi_render != NULL) {
        s_midi_render(out, frames);
    }
    for (v = 0; v < MIXER_VOICES; v++) {
        struct voice *voice = &s_voices[v];
        int gain = voice->volume * 192 / MIXER_VOLUME_MAX;

        for (i = 0; i < frames && voice->active; i++) {
            u32 index = (u32)(voice->pos >> 16);
            int mixed;

            if (index >= voice->size) {
                if (voice->loops == 1) {
                    voice->active = 0;
                    break;
                }
                if (voice->loops > 1) {
                    voice->loops--;
                }
                voice->pos = 0;
                index = 0;
            }
            mixed = out[i] + ((int)voice->data[index] - 128) * gain;
            out[i] = (short)(mixed > 32767 ? 32767 : mixed < -32768 ? -32768 : mixed);
            voice->pos += voice->step;
        }
    }
    aitd_mutex_unlock(&s_lock);
}

void platform_set_music_render(void (*render)(short *out, int frames, int rate))
{
    aitd_mutex_lock(&s_lock);
    s_music_render = render;
    aitd_mutex_unlock(&s_lock);
}

void mixer_set_midi_render(void (*render)(short *out, int frames))
{
    aitd_mutex_lock(&s_lock);
    s_midi_render = render;
    aitd_mutex_unlock(&s_lock);
}

int platform_sound_init(void)
{
    if (!s_audio_open) {
        s_audio_open = backend_audio_open();
    }
    return s_audio_open;
}

void platform_sound_shutdown(void)
{
    if (s_audio_open) {
        backend_audio_close();
        s_audio_open = 0;
    }
    platform_sound_stop();
}

void platform_sound_play_voice(int voice, const void *sample, u32 size, u32 rate, int loops,
                                int volume)
{
    struct voice *v;
    u8 *copy;

    if (voice < 0 || voice >= MIXER_VOICES || sample == NULL || size == 0 || rate == 0) {
        return;
    }
    copy = malloc(size);
    if (copy == NULL) {
        return;
    }
    memcpy(copy, sample, size);

    aitd_mutex_lock(&s_lock);
    v = &s_voices[voice];
    free(v->data);
    v->data = copy;
    v->size = size;
    v->step = (u32)(((u64)rate << 16) / MIXER_RATE);
    v->pos = 0;
    v->loops = loops;
    v->volume = volume < 0 ? 0 : volume > MIXER_VOLUME_MAX ? MIXER_VOLUME_MAX : volume;
    v->active = 1;
    aitd_mutex_unlock(&s_lock);
}

void platform_sound_play(const void *sample, u32 size, u32 rate, int loops)
{
    platform_sound_play_voice(0, sample, size, rate, loops, MIXER_VOLUME_MAX);
}

void platform_sound_stop_voice(int voice)
{
    struct voice *v;

    if (voice < 0 || voice >= MIXER_VOICES) {
        return;
    }
    aitd_mutex_lock(&s_lock);
    v = &s_voices[voice];
    v->active = 0;
    free(v->data);
    v->data = NULL;
    v->size = 0;
    aitd_mutex_unlock(&s_lock);
}

void platform_sound_stop(void)
{
    int v;

    for (v = 0; v < MIXER_VOICES; v++) {
        platform_sound_stop_voice(v);
    }
}

int platform_sound_voice_playing(int voice)
{
    int active;

    if (voice < 0 || voice >= MIXER_VOICES) {
        return 0;
    }
    aitd_mutex_lock(&s_lock);
    active = s_voices[voice].active;
    aitd_mutex_unlock(&s_lock);
    return active;
}

int platform_sound_playing(void)
{
    return platform_sound_voice_playing(0);
}

void platform_sound_voice_volume(int voice, int volume)
{
    if (voice < 0 || voice >= MIXER_VOICES) {
        return;
    }
    aitd_mutex_lock(&s_lock);
    s_voices[voice].volume = volume < 0 ? 0 : volume > MIXER_VOLUME_MAX ? MIXER_VOLUME_MAX : volume;
    aitd_mutex_unlock(&s_lock);
}

/* ---- CD audio ---------------------------------------------------------- */

/* The original treated a drive failure as fatal after five retries
 * (0x407326..0x407389). Here a missing track is silence. */
int platform_cdaudio_init(void)
{
    return 1;
}

void platform_cdaudio_shutdown(void)
{
    platform_cdaudio_stop();
}

/* Called with the lock held. */
static void cd_fill(void)
{
    u32 want = s_cd_frames - s_cd_pos < CD_BLOCK ? s_cd_frames - s_cd_pos : CD_BLOCK;
    size_t got;

    s_cd_block_at = s_cd_pos;
    s_cd_block_len = 0;
    if (fseek(s_cd_file, s_cd_start + (long)s_cd_pos * 4, SEEK_SET) != 0) {
        return;
    }
    got = fread(s_cd_block, 4, want, s_cd_file);
    if (s_cd_swap) {
        u8 *b = (u8 *)s_cd_block;
        size_t k;

        for (k = 0; k < got * 4; k += 2) {
            u8 t = b[k];
            b[k] = b[k + 1];
            b[k + 1] = t;
        }
    }
    s_cd_block_len = (u32)got;
}

static void cd_render(short *out, int frames, int rate)
{
    int i;

    (void)rate;     /* the mixer runs at the CD rate */
    for (i = 0; i < frames; i++) {
        u32 at;

        if (s_cd_file == NULL || s_cd_pos >= s_cd_frames) {
            out[i] = 0;
            continue;
        }
        if (s_cd_pos < s_cd_block_at || s_cd_pos >= s_cd_block_at + s_cd_block_len) {
            cd_fill();
            if (s_cd_block_len == 0) {
                s_cd_pos = s_cd_frames;     /* a short file: the track ends */
                out[i] = 0;
                continue;
            }
        }
        at = (s_cd_pos - s_cd_block_at) * 2;
        out[i] = (short)(((int)s_cd_block[at] + s_cd_block[at + 1]) / 2);
        s_cd_pos++;
    }
}

/* MP3 frames into s_cd_block, in the channels of the first frame, until it
 * is full. Returns the frames decoded, 0 at the end of the file. */
static u32 mp3_decode_block(void)
{
    static short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    u32 got = 0;

    while (got + 1152 <= CD_BLOCK) {
        mp3dec_frame_info_t info;
        int samples, k;

        if (s_mp3_len < sizeof(s_mp3_buf)) {
            s_mp3_len += fread(s_mp3_buf + s_mp3_len, 1, sizeof(s_mp3_buf) - s_mp3_len, s_mp3);
        }
        if (s_mp3_len == 0) {
            break;
        }
        samples = mp3dec_decode_frame(&s_mp3_dec, s_mp3_buf, (int)s_mp3_len, pcm, &info);
        if (info.frame_bytes == 0) {
            s_mp3_len = 0;      /* no frame in what is left: the end */
            break;
        }
        s_mp3_len -= (size_t)info.frame_bytes;
        memmove(s_mp3_buf, s_mp3_buf + info.frame_bytes, s_mp3_len);
        for (k = 0; k < samples; k++, got++) {
            int l = pcm[k * info.channels], r = pcm[k * info.channels + info.channels - 1];

            if (s_dec_channels == 1) {
                s_cd_block[got] = (short)((l + r) / 2);
            } else {
                s_cd_block[got * 2] = (short)l;
                s_cd_block[got * 2 + 1] = (short)r;
            }
        }
    }
    return got;
}

/* Called with the lock held. */
static void decoded_render(short *out, int frames, int rate)
{
    int i;

    (void)rate;     /* the mixer runs at the CD rate */
    for (i = 0; i < frames; i++) {
        u32 at;

        while (!s_dec_ended && s_dec_at >= s_cd_block_len) {
            s_dec_at -= s_cd_block_len;
            s_cd_block_len = s_ogg != NULL
                ? (u32)stb_vorbis_get_samples_short_interleaved(
                      s_ogg, s_dec_channels, s_cd_block, CD_BLOCK * s_dec_channels)
                : mp3_decode_block();
            if (s_cd_block_len == 0) {
                s_dec_ended = 1;
            }
        }
        if (s_dec_ended) {
            out[i] = 0;
            continue;
        }
        at = s_dec_at;
        out[i] = s_dec_channels == 1 ? s_cd_block[at]
               : (short)(((int)s_cd_block[at * 2] + s_cd_block[at * 2 + 1]) / 2);
        s_dec_part += s_dec_rate;
        s_dec_at += s_dec_part / MIXER_RATE;
        s_dec_part %= MIXER_RATE;
    }
}

/* An Ogg Vorbis file, from the start to the end. */
static int ogg_start(const char *path)
{
    stb_vorbis_info info;
    stb_vorbis *v;
    int err = 0;

    v = stb_vorbis_open_filename(path, &err, NULL);
    if (v == NULL) {
        fprintf(stderr, "cd audio: cannot decode %s (%d)\n", path, err);
        return 0;
    }
    info = stb_vorbis_get_info(v);
    if (info.channels < 1 || info.sample_rate == 0) {
        stb_vorbis_close(v);
        return 0;
    }
    aitd_mutex_lock(&s_lock);
    s_ogg = v;
    s_dec_channels = info.channels == 1 ? 1 : 2;
    s_dec_rate = info.sample_rate;
    s_dec_at = 0;
    s_dec_part = 0;
    s_dec_ended = 0;
    s_cd_block_len = 0;
    s_music_render = decoded_render;
    aitd_mutex_unlock(&s_lock);
    return 1;
}

/* An MP3 file, from the start to the end. Its first frame gives the rate
 * and the channels. */
static int mp3_start(const char *path)
{
    mp3dec_frame_info_t info;
    FILE *f = fopen(path, "rb");
    u8 head[10];
    long skip = 0;

    if (f == NULL) {
        return 0;
    }
    /* An ID3v2 tag ahead of the frames: syncsafe size, and a footer. */
    if (fread(head, 1, 10, f) == 10 && memcmp(head, "ID3", 3) == 0) {
        skip = 10 + (((long)head[6] & 0x7f) << 21 | ((long)head[7] & 0x7f) << 14
                     | ((long)head[8] & 0x7f) << 7 | ((long)head[9] & 0x7f))
             + ((head[5] & 0x10) ? 10 : 0);
    }
    aitd_mutex_lock(&s_lock);
    s_mp3 = f;
    fseek(s_mp3, skip, SEEK_SET);
    mp3dec_init(&s_mp3_dec);
    s_mp3_len = fread(s_mp3_buf, 1, sizeof(s_mp3_buf), s_mp3);
    /* The first frame's header, found without decoding it. */
    memset(&info, 0, sizeof(info));
    if (s_mp3_len > 0) {
        mp3dec_decode_frame(&s_mp3_dec, s_mp3_buf, (int)s_mp3_len, NULL, &info);
    }
    if (info.frame_bytes == 0 || info.hz <= 0 || info.channels <= 0) {
        s_mp3 = NULL;
        aitd_mutex_unlock(&s_lock);
        fclose(f);
        fprintf(stderr, "cd audio: cannot decode %s\n", path);
        return 0;
    }
    mp3dec_init(&s_mp3_dec);
    s_dec_channels = info.channels == 1 ? 1 : 2;
    s_dec_rate = (u32)info.hz;
    s_dec_at = 0;
    s_dec_part = 0;
    s_dec_ended = 0;
    s_cd_block_len = 0;
    s_music_render = decoded_render;
    aitd_mutex_unlock(&s_lock);
    return 1;
}

/* Ogg Vorbis files start with an "OggS" page, whatever their name. */
static int is_ogg(const char *path)
{
    FILE *f = fopen(path, "rb");
    char magic[4];
    int ogg;

    if (f == NULL) {
        return 0;
    }
    ogg = fread(magic, 1, 4, f) == 4 && memcmp(magic, "OggS", 4) == 0;
    fclose(f);
    return ogg;
}

static u32 le32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

/* A ripped track as a WAV file in the CD's own format, 16 bit stereo at
 * 44.1 kHz. Finds where its samples start. */
static int wav_location(const char *path, long *offset, u32 *frames)
{
    FILE *f = fopen(path, "rb");
    u8 header[12], chunk[8], fmt[16];
    int format_ok = 0, found = 0;

    if (f == NULL) {
        return 0;
    }
    if (fread(header, 1, 12, f) == 12 && memcmp(header, "RIFF", 4) == 0
        && memcmp(header + 8, "WAVE", 4) == 0) {
        while (fread(chunk, 1, 8, f) == 8) {
            u32 size = le32(chunk + 4);

            if (memcmp(chunk, "fmt ", 4) == 0 && size >= 16) {
                if (fread(fmt, 1, 16, f) != 16) {
                    break;
                }
                format_ok = fmt[0] == 1 && fmt[2] == 2 && le32(fmt + 4) == 44100 && fmt[14] == 16;
                fseek(f, (long)(size - 16 + (size & 1)), SEEK_CUR);
            } else if (memcmp(chunk, "data", 4) == 0) {
                if (format_ok) {
                    *offset = ftell(f);
                    *frames = size / 4;
                    found = 1;
                }
                break;
            } else {
                fseek(f, (long)(size + (size & 1)), SEEK_CUR);
            }
        }
    }
    fclose(f);
    return found;
}

static int cd_start(const char *path, long offset, u32 frames, int swap)
{
    FILE *f = fopen(path, "rb");

    if (f == NULL) {
        return 0;
    }
    aitd_mutex_lock(&s_lock);
    s_cd_file = f;
    s_cd_start = offset;
    s_cd_frames = frames;
    s_cd_pos = 0;
    s_cd_swap = swap;
    s_cd_block_at = s_cd_block_len = 0;
    s_music_render = cd_render;
    aitd_mutex_unlock(&s_lock);
    return 1;
}

/* A ripped track in the data folder, or in its music folder, where the GOG
 * releases keep them (MUSIC/Track02.ogg). */
static int resolve_track(const char *name, char *path, size_t path_size)
{
    char dir[1024];

    return platform_resolve_path(name, path, path_size)
        || (platform_find_in_dir(common_data_dir(), "music", dir, sizeof(dir))
            && platform_is_directory(dir)
            && platform_find_in_dir(dir, name, path, path_size));
}

int platform_cdaudio_has_track(int track)
{
    static const char *const ext[] = { "wav", "ogg", "mp3", "m4a", "aiff", "aif" };
    char path[1024];
    char name[64];
    long offset;
    u32 frames;
    int swap;
    size_t i;

    if (cdimage_is_open()
        && cdimage_audio_location(track, path, sizeof(path), &offset, &frames, &swap)) {
        return 1;
    }
    for (i = 0; i < sizeof(ext) / sizeof(ext[0]); i++) {
        snprintf(name, sizeof(name), "track%02d.%s", track, ext[i]);
        if (resolve_track(name, path, sizeof(path))) {
            return 1;
        }
    }
    return 0;
}

void platform_cdaudio_play_track(int track)
{
    static const char *const ext[] = { "m4a", "aiff", "aif" };
    char path[1024];
    char name[64];
    long offset = 0;
    u32 frames = 0;
    int swap = 0;
    size_t i;

    platform_cdaudio_stop();
    if (cdimage_is_open()
        && cdimage_audio_location(track, path, sizeof(path), &offset, &frames, &swap)) {
        if (getenv("AITD_TRACE") != NULL) {
            fprintf(stderr, "cd track %d from the disc image: %u frames\n", track, frames);
        }
        if (frames != 0 ? cd_start(path, offset, frames, swap)
                        : is_ogg(path) ? ogg_start(path)
                                       : mp3_start(path) || backend_cd_file_play(path)) {
            return;
        }
    }

    snprintf(name, sizeof(name), "track%02d.wav", track);
    if (resolve_track(name, path, sizeof(path))
        && wav_location(path, &offset, &frames) && cd_start(path, offset, frames, 0)) {
        return;
    }
    snprintf(name, sizeof(name), "track%02d.ogg", track);
    if (resolve_track(name, path, sizeof(path)) && is_ogg(path) && ogg_start(path)) {
        return;
    }
    snprintf(name, sizeof(name), "track%02d.mp3", track);
    if (resolve_track(name, path, sizeof(path)) && mp3_start(path)) {
        return;
    }
    for (i = 0; i < sizeof(ext) / sizeof(ext[0]); i++) {
        snprintf(name, sizeof(name), "track%02d.%s", track, ext[i]);
        if (resolve_track(name, path, sizeof(path)) && backend_cd_file_play(path)) {
            return;
        }
    }
}

void platform_cdaudio_stop(void)
{
    if (s_cd_file != NULL) {
        aitd_mutex_lock(&s_lock);
        if (s_music_render == cd_render) {
            s_music_render = NULL;
        }
        fclose(s_cd_file);
        s_cd_file = NULL;
        s_cd_frames = s_cd_pos = 0;
        aitd_mutex_unlock(&s_lock);
    }
    if (s_ogg != NULL) {
        aitd_mutex_lock(&s_lock);
        if (s_music_render == decoded_render) {
            s_music_render = NULL;
        }
        stb_vorbis_close(s_ogg);
        s_ogg = NULL;
        aitd_mutex_unlock(&s_lock);
    }
    if (s_mp3 != NULL) {
        aitd_mutex_lock(&s_lock);
        if (s_music_render == decoded_render) {
            s_music_render = NULL;
        }
        fclose(s_mp3);
        s_mp3 = NULL;
        aitd_mutex_unlock(&s_lock);
    }
    backend_cd_file_stop();
}

int platform_cdaudio_playing(void)
{
    if (s_cd_file != NULL) {
        return s_cd_pos < s_cd_frames;
    }
    if (s_ogg != NULL || s_mp3 != NULL) {
        return !s_dec_ended;
    }
    return backend_cd_file_playing();
}
