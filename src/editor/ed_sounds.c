/*
 * ed_sounds.c - the sounds viewer: a project's sounds/NNN.wav and
 * music/NNN.mid (docs/projects.md), to check and to hear.
 *
 * Each list shows the files the project has, and what the pack step
 * makes of them: a WAVE file's format and length, or why it is not one
 * the game plays; a MIDI file's format and tracks. Play sounds a file
 * the way the game will (a WAVE made mono 8 bit, a MIDI file through the
 * host's synthesizer); Stop ends it. Scripts play them by number: SAMPLE,
 * ANIM_SAMPLE and the like for sounds, MUSIC for music.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "platform.h"
#include "raster.h"
#include "editor/ed_ui.h"
#include "editor/project.h"

enum { MAX_FILES = 256 };

struct list {
    const char *folder, *ext;
    int numbers[MAX_FILES], count, row, first;
};

static struct list s_sounds = { "sounds", "wav", { 0 }, 0, 0, 0 };
static struct list s_music = { "music", "mid", { 0 }, 0, 0, 0 };
static int s_scanned;
static char s_status[160];
static u8 *s_playing;           /* the samples the mixer is playing from */

static void file_name(char *out, size_t size, const struct list *l, int n)
{
    snprintf(out, size, "%s/%s/%03d.%s", project_dir(), l->folder, n, l->ext);
}

static u8 *read_all(const char *path, u32 *size)
{
    FILE *f = fopen(path, "rb");
    long n;
    u8 *data;

    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc((size_t)(n > 0 ? n : 1));
    if (data != NULL && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    *size = (u32)n;
    return data;
}

static void scan(struct list *l)
{
    char path[1200];
    FILE *f;
    int n;

    l->count = 0;
    for (n = 0; n < MAX_FILES; n++) {
        file_name(path, sizeof(path), l, n);
        if ((f = fopen(path, "rb")) != NULL) {
            fclose(f);
            l->numbers[l->count++] = n;
        }
    }
}

static struct list *s_row_list;

static void row(int index, char *out, size_t size)
{
    char path[1200];
    u32 n = 0;
    u8 *data;
    int number = s_row_list->numbers[index];

    file_name(path, sizeof(path), s_row_list, number);
    data = read_all(path, &n);
    if (s_row_list == &s_sounds) {
        struct project_wav w;

        if (data != NULL && project_wav_info(data, n, &w)) {
            snprintf(out, size, "%03d  %u Hz %d bit %s  %u.%02u s", number, (unsigned)w.rate, w.bits,
                     w.channels == 1 ? "mono" : "stereo", (unsigned)(w.frames / w.rate),
                     (unsigned)(w.frames % w.rate * 100 / w.rate));
        } else {
            snprintf(out, size, "%03d  %s", number, data != NULL ? w.why : "cannot be read");
        }
    } else if (data != NULL && n >= 14 && memcmp(data, "MThd", 4) == 0) {
        snprintf(out, size, "%03d  MIDI format %d, %d track%s, %u bytes", number,
                 data[8] << 8 | data[9], data[10] << 8 | data[11],
                 (data[10] << 8 | data[11]) == 1 ? "" : "s", (unsigned)n);
    } else {
        snprintf(out, size, "%03d  not a standard MIDI file", number);
    }
    free(data);
}

static void stop(void)
{
    platform_sound_stop();
    platform_midi_stop();
    free(s_playing);
    s_playing = NULL;
}

static void play(struct list *l)
{
    char path[1200];
    u32 n = 0, frames, rate;
    u8 *data, *pcm;

    if (l->row < 0 || l->row >= l->count) {
        return;
    }
    stop();
    file_name(path, sizeof(path), l, l->numbers[l->row]);
    if ((data = read_all(path, &n)) == NULL) {
        snprintf(s_status, sizeof(s_status), "Cannot read %s/%03d.%s", l->folder,
                 l->numbers[l->row], l->ext);
        return;
    }
    if (l == &s_sounds) {
        if (project_wav_mono8(data, n, NULL, &pcm, &frames, &rate)) {
            s_playing = pcm;
            platform_sound_play(pcm, frames, rate, 1);
            snprintf(s_status, sizeof(s_status), "Playing sound %d", l->numbers[l->row]);
        } else {
            snprintf(s_status, sizeof(s_status), "Sound %d is not one the game plays",
                     l->numbers[l->row]);
        }
    } else if (platform_midi_play(data, n, 0)) {
        snprintf(s_status, sizeof(s_status), "Playing music %d", l->numbers[l->row]);
    } else {
        snprintf(s_status, sizeof(s_status), "This host plays no MIDI, or not this file");
    }
    free(data);
}

static void panel(const struct ed_box *box, struct list *l, const char *title)
{
    s16 y = ed_panel(box, title), x = (s16)(box->x1 + 4);
    s16 bottom = (s16)(box->y2 - ed_widget_height() - 4);

    s_row_list = l;
    ed_list(box->x1, y, box->x2, (s16)(bottom - 2), l->count, &l->row, &l->first, row);
    if (l->count == 0) {
        ed_text(x, (s16)(y + 4), "none", g_ed.grey);
    }
    if (ed_button(x, bottom, "Play")) {
        play(l);
    }
    if (ed_button((s16)(x + 48), bottom, "Stop")) {
        stop();
        s_status[0] = '\0';
    }
}

static void sounds_draw(void)
{
    struct ed_layout l;
    struct ed_box sounds, music;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    if (!game_is_project() || project_dir() == NULL) {
        ed_text(8, (s16)(ed_top() + 8), "The sounds and music of a game made with the engine",
                g_ed.white);
        ed_text(8, (s16)(ed_top() + 8 + ed_line()), "are heard here; this is not one.", g_ed.white);
        ed_bars(12, "Tab next  F10 back");
        return;
    }
    if (!s_scanned) {
        scan(&s_sounds);
        scan(&s_music);
        s_scanned = 1;
    }
    sounds = l.top;
    sounds.y2 = (s16)(l.top.y2 - 2);
    music = l.bottom;
    music.y2 = (s16)(l.bottom.y2 - ed_line() - 4);
    panel(&sounds, &s_sounds, "sounds/NNN.wav: SAMPLE, ANIM_SAMPLE and the like play them");
    panel(&music, &s_music, "music/NNN.mid: MUSIC plays them");
    ed_text(4, (s16)(l.bottom.y2 - ed_line()), s_status, g_ed.accent);
    ed_bars(12, "Play sounds a file as the game will  Build and play puts new ones in");
}

static void sounds_open(void)
{
    s_scanned = 0;      /* files may have come since */
}

static void sounds_close(void)
{
    stop();
}

static void sounds_key(int sc)
{
    ed_list_key(sc, &s_sounds.row, s_sounds.count, 10);
}

const struct ed_viewer ed_view_sounds = {
    "Sounds", sounds_open, sounds_close, sounds_key, sounds_draw
};
