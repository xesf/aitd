/*
 * vita.c - PlayStation Vita backend (VitaSDK).
 *
 *   video   the 8 bit frame expanded to 32 bit and stretched 4:3 into a
 *           960 x 544 framebuffer in CDRAM, by the CPU
 *   input   the buttons and the left stick, through pad.c
 *   sound   one mono BGM port at 44.1 kHz, fed by an audio thread
 *   music   MIDI from a soundfont in the game folder (midi_tsf.c)
 *
 * One package holds every game. At start it looks for game data in the
 * folders of ux0:data/aitd and, with more than one game there, asks which to
 * play; the engine itself tells the games apart by their files (game.c).
 */

#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/dirent.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "platform.h"
#include "platforms/backend.h"
#include "platforms/pad.h"

#define DATA_ROOT "ux0:data/aitd"
#define MAX_GAMES 16

/* The editor's 8 x 8 font (ed_font8.c), characters 32..126. */
extern const u8 g_ed_font8[95][8];

/* Up to 512 MB of the heap; the engine and a disc image's index fit
 * easily. */
int _newlib_heap_size_user = 192 * 1024 * 1024;

#define SCREEN_W 960
#define SCREEN_H 544
#define FB_SIZE (((SCREEN_W * SCREEN_H * 4) + 0x3ffff) & ~0x3ffff)

static void *s_fb[2];
static SceUID s_fb_block[2];
static int s_back;
static int s_width, s_height;
static u32 s_palette[256];       /* ABGR, as the display reads it */
static u8 s_rgb[768];
static u8 *s_frame;

/* ---- events -------------------------------------------------------------- */

#define EVENT_QUEUE_SIZE 64
static struct platform_event s_events[EVENT_QUEUE_SIZE];
static int s_event_head, s_event_tail;

static void event_push(enum platform_event_kind kind, int code)
{
    int next = (s_event_tail + 1) % EVENT_QUEUE_SIZE;

    if (next == s_event_head) {
        return;
    }
    s_events[s_event_tail].kind = kind;
    s_events[s_event_tail].code = code;
    s_events[s_event_tail].x = 0;
    s_events[s_event_tail].y = 0;
    s_event_tail = next;
}

static void pad_emit(int down, int scancode)
{
    event_push(down ? PLATFORM_EVENT_KEY_DOWN : PLATFORM_EVENT_KEY_UP, scancode);
}

/* ---- video --------------------------------------------------------------- */

static void *alloc_cdram(SceUID *block)
{
    void *base = NULL;

    *block = sceKernelAllocMemBlock("aitd fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
                                    FB_SIZE, NULL);
    if (*block < 0 || sceKernelGetMemBlockBase(*block, &base) < 0) {
        return NULL;
    }
    memset(base, 0, FB_SIZE);
    return base;
}

static void show(void *fb)
{
    SceDisplayFrameBuf frame;

    memset(&frame, 0, sizeof(frame));
    frame.size = sizeof(frame);
    frame.base = fb;
    frame.pitch = SCREEN_W;
    frame.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    frame.width = SCREEN_W;
    frame.height = SCREEN_H;
    sceDisplaySetFrameBuf(&frame, SCE_DISPLAY_SETBUF_NEXTFRAME);
}

/* The two framebuffers; made once, by the game chooser or the video. */
static int ensure_fb(void)
{
    int i;

    for (i = 0; i < 2; i++) {
        if (s_fb[i] == NULL) {
            s_fb[i] = alloc_cdram(&s_fb_block[i]);
            if (s_fb[i] == NULL) {
                return 0;
            }
        }
    }
    return 1;
}

int platform_video_init(const char *title, int width, int height)
{
    int i;

    (void)title;
    s_width = width;
    s_height = height;
    s_frame = calloc((size_t)width * height, 1);
    scePowerSetArmClockFrequency(444);
    if (!ensure_fb()) {
        return 0;
    }
    for (i = 0; i < 2; i++) {
        memset(s_fb[i], 0, FB_SIZE);    /* the game chooser may have drawn */
    }
    for (i = 0; i < 256; i++) {
        s_palette[i] = 0xff000000u | (u32)i << 16 | (u32)i << 8 | (u32)i;
    }
    show(s_fb[0]);
    s_back = 1;
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    return 1;
}

/* The frame keeps the game's size here; the editor stays at that size. */
int platform_video_set_mode(int width, int height)
{
    (void)width;
    (void)height;
    return 0;
}

void platform_video_shutdown(void)
{
    int i;

    for (i = 0; i < 2; i++) {
        if (s_fb[i] != NULL) {
            sceKernelFreeMemBlock(s_fb_block[i]);
            s_fb[i] = NULL;
        }
    }
    free(s_frame);
    s_frame = NULL;
}

void platform_video_set_palette(const u8 *palette)
{
    int i;

    memcpy(s_rgb, palette, sizeof(s_rgb));
    for (i = 0; i < 256; i++) {
        s_palette[i] = 0xff000000u | (u32)palette[i * 3 + 2] << 16
                     | (u32)palette[i * 3 + 1] << 8 | palette[i * 3];
    }
}

void platform_video_present(const u8 *indexed_pixels, int width, int height)
{
    /* 4:3 in the middle of the panel: 725 x 544. */
    const int out_w = SCREEN_H * 4 / 3, out_x = (SCREEN_W - out_w) / 2;
    static int columns[SCREEN_W];
    static int columns_for;
    u32 *fb = s_fb[s_back];
    int x, y;

    if (s_frame == NULL || width != s_width || height != s_height) {
        return;
    }
    memcpy(s_frame, indexed_pixels, (size_t)width * height);
    if (columns_for != width) {
        for (x = 0; x < out_w; x++) {
            columns[x] = x * width / out_w;
        }
        columns_for = width;
    }
    for (y = 0; y < SCREEN_H; y++) {
        const u8 *row = indexed_pixels + (size_t)(y * height / SCREEN_H) * width;
        u32 *out = fb + y * SCREEN_W + out_x;

        for (x = 0; x < out_w; x++) {
            out[x] = s_palette[row[columns[x]]];
        }
    }
    show(fb);
    sceDisplayWaitVblankStart();
    s_back ^= 1;
}

void platform_set_icon(const char *resource_name)
{
    (void)resource_name;
}

void platform_set_cursor(int cursor_id)
{
    (void)cursor_id;
}

static void pad_poll(void)
{
    static const struct { unsigned vita; unsigned button; } map[] = {
        { SCE_CTRL_UP, PAD_UP }, { SCE_CTRL_DOWN, PAD_DOWN },
        { SCE_CTRL_LEFT, PAD_LEFT }, { SCE_CTRL_RIGHT, PAD_RIGHT },
        { SCE_CTRL_CROSS, PAD_A }, { SCE_CTRL_CIRCLE, PAD_B },
        { SCE_CTRL_SQUARE, PAD_X }, { SCE_CTRL_TRIANGLE, PAD_Y },
        { SCE_CTRL_LTRIGGER, PAD_L }, { SCE_CTRL_RTRIGGER, PAD_R },
        { SCE_CTRL_START, PAD_START }, { SCE_CTRL_SELECT, PAD_SELECT },
    };
    SceCtrlData data;
    unsigned mask = 0;
    size_t i;

    memset(&data, 0, sizeof(data));
    sceCtrlPeekBufferPositive(0, &data, 1);
    for (i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (data.buttons & map[i].vita) {
            mask |= map[i].button;
        }
    }
    pad_update(mask, ((int)data.lx - 128) * 256, ((int)data.ly - 128) * 256, pad_emit);
}

int platform_poll_event(struct platform_event *out)
{
    pad_poll();
    if (s_event_head == s_event_tail) {
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENT_QUEUE_SIZE;
    return 1;
}

u32 platform_get_ticks(void)
{
    static SceUInt64 start;
    SceUInt64 now = sceKernelGetProcessTimeWide();

    if (start == 0) {
        start = now;
    }
    return (u32)((now - start) / 1000);
}

void platform_delay(u32 milliseconds)
{
    sceKernelDelayThread(milliseconds * 1000);
}

/* ---- audio --------------------------------------------------------------- */

#define AUDIO_FRAMES 1024

static int s_port = -1;
static volatile int s_audio_running;
static SceUID s_audio_thread = -1;

static int audio_thread(SceSize args, void *argp)
{
    static short buffers[2][AUDIO_FRAMES];
    int which = 0;

    (void)args;
    (void)argp;
    while (s_audio_running) {
        mixer_render(buffers[which], AUDIO_FRAMES);
        sceAudioOutOutput(s_port, buffers[which]);
        which ^= 1;
    }
    return 0;
}

int backend_audio_open(void)
{
    s_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, AUDIO_FRAMES, MIXER_RATE,
                                 SCE_AUDIO_OUT_MODE_MONO);
    if (s_port < 0) {
        return 0;
    }
    s_audio_running = 1;
    s_audio_thread = sceKernelCreateThread("aitd audio", audio_thread, 0x10000100 - 10,
                                           0x10000, 0, 0, NULL);
    if (s_audio_thread < 0) {
        sceAudioOutReleasePort(s_port);
        s_port = -1;
        return 0;
    }
    sceKernelStartThread(s_audio_thread, 0, NULL);
    return 1;
}

void backend_audio_close(void)
{
    if (s_port < 0) {
        return;
    }
    s_audio_running = 0;
    sceKernelWaitThreadEnd(s_audio_thread, NULL, NULL);
    sceKernelDeleteThread(s_audio_thread);
    sceAudioOutReleasePort(s_port);
    s_port = -1;
}

int backend_cd_file_play(const char *path)
{
    (void)path;
    return 0;
}

void backend_cd_file_stop(void)
{
}

int backend_cd_file_playing(void)
{
    return 0;
}

/* ---- files and dialogs --------------------------------------------------- */

/* ---- game chooser -------------------------------------------------------- */

struct found_game {
    int id;                 /* enum game_id, to order the list */
    char dir[64];           /* the folder under DATA_ROOT */
    char label[96];
};

static char s_game_dir[64];
static int s_picked;

static int path_exists(const char *path)
{
    SceIoStat st;

    return sceIoGetstat(path, &st) >= 0;
}

static int found_before(const struct found_game *a, const struct found_game *b)
{
    return a->id != b->id ? a->id < b->id : strcmp(a->dir, b->dir) < 0;
}

/* Every folder of DATA_ROOT that holds a game's marker file, in game order. */
static int scan_games(struct found_game *list, int max)
{
    SceUID dir = sceIoDopen(DATA_ROOT);
    SceIoDirent entry;
    int n = 0;

    if (dir < 0) {
        return 0;
    }
    memset(&entry, 0, sizeof(entry));
    while (n < max && sceIoDread(dir, &entry) > 0) {
        int id;

        if (SCE_S_ISDIR(entry.d_stat.st_mode) && strlen(entry.d_name) < sizeof(list[0].dir)) {
            for (id = GAME_AITD1; id <= GAME_TIMEGATE; id++) {
                const struct game_profile *p = game_profile_by_id((enum game_id)id);
                char path[192];
                struct found_game *g = &list[n];
                int j;

                snprintf(path, sizeof(path), DATA_ROOT "/%s/%s", entry.d_name, p->marker_file);
                if (!path_exists(path)) {
                    continue;
                }
                g->id = id;
                snprintf(g->dir, sizeof(g->dir), "%s", entry.d_name);
                snprintf(g->label, sizeof(g->label), "%s", p->name);
                if (id == GAME_TIMEGATE) {
                    snprintf(path, sizeof(path), DATA_ROOT "/%s/640", entry.d_name);
                    snprintf(g->label, sizeof(g->label), "%s (%s)", p->name,
                             path_exists(path) ? "Windows" : "DOS");
                }
                for (j = n; j > 0 && found_before(&list[j], &list[j - 1]); j--) {
                    struct found_game t = list[j];

                    list[j] = list[j - 1];
                    list[j - 1] = t;
                }
                n++;
                break;
            }
        }
        memset(&entry, 0, sizeof(entry));
    }
    sceIoDclose(dir);
    return n;
}

#define COL(r, g, b) (0xff000000u | (u32)(b) << 16 | (u32)(g) << 8 | (u32)(r))

static void fill(int x, int y, int w, int h, u32 colour)
{
    u32 *fb = s_fb[0];
    int i, j;

    for (j = y; j < y + h && j < SCREEN_H; j++) {
        for (i = x; i < x + w && i < SCREEN_W; i++) {
            fb[j * SCREEN_W + i] = colour;
        }
    }
}

static void text(int x, int y, int scale, u32 colour, const char *s)
{
    u32 *fb = s_fb[0];

    for (; *s != '\0'; s++, x += 8 * scale) {
        int c = (unsigned char)*s;
        int row, col, sy, sx;

        if (c < 32 || c > 126) {
            continue;
        }
        for (row = 0; row < 8; row++) {
            for (col = 0; col < 8; col++) {
                if (!(g_ed_font8[c - 32][row] >> col & 1)) {
                    continue;
                }
                for (sy = 0; sy < scale; sy++) {
                    for (sx = 0; sx < scale; sx++) {
                        int px = x + col * scale + sx, py = y + row * scale + sy;

                        if (px >= 0 && px < SCREEN_W && py >= 0 && py < SCREEN_H) {
                            fb[py * SCREEN_W + px] = colour;
                        }
                    }
                }
            }
        }
    }
}

static void draw_menu(const struct found_game *list, int n, int sel)
{
    char line[160];
    int i;

    fill(0, 0, SCREEN_W, SCREEN_H, COL(8, 8, 12));
    text(60, 50, 4, COL(236, 226, 200), "Choose a game");
    for (i = 0; i < n; i++) {
        int y = 150 + i * 44;

        if (i == sel) {
            fill(50, y - 8, SCREEN_W - 100, 40, COL(60, 52, 30));
        }
        text(70, y, 3, i == sel ? COL(255, 240, 160) : COL(170, 165, 150), list[i].label);
    }
    snprintf(line, sizeof(line), DATA_ROOT "/%s", list[sel].dir);
    text(60, SCREEN_H - 90, 2, COL(120, 120, 120), line);
    text(60, SCREEN_H - 50, 2, COL(150, 150, 150), "Up/Down choose    X play    O quit");
    show(s_fb[0]);
}

/* Waits for X or O; returns 1 for X. */
static int wait_button(void)
{
    unsigned held = ~0u;

    for (;;) {
        SceCtrlData pad;
        unsigned press;

        memset(&pad, 0, sizeof(pad));
        sceCtrlPeekBufferPositive(0, &pad, 1);
        press = pad.buttons & ~held;
        held = pad.buttons;
        if (press & (SCE_CTRL_CROSS | SCE_CTRL_START)) {
            return 1;
        }
        if (press & SCE_CTRL_CIRCLE) {
            return 0;
        }
        sceDisplayWaitVblankStart();
    }
}

/* Returns the chosen entry, or -1 to quit. */
static int choose_game(const struct found_game *list, int n, int sel)
{
    unsigned held = ~0u;
    int dirty = 1;

    for (;;) {
        SceCtrlData pad;
        unsigned press;

        memset(&pad, 0, sizeof(pad));
        sceCtrlPeekBufferPositive(0, &pad, 1);
        press = pad.buttons & ~held;
        held = pad.buttons;
        if (press & SCE_CTRL_UP) {
            sel = (sel + n - 1) % n;
            dirty = 1;
        }
        if (press & SCE_CTRL_DOWN) {
            sel = (sel + 1) % n;
            dirty = 1;
        }
        if (press & (SCE_CTRL_CROSS | SCE_CTRL_START)) {
            return sel;
        }
        if (press & SCE_CTRL_CIRCLE) {
            return -1;
        }
        if (dirty) {
            draw_menu(list, n, sel);
            dirty = 0;
        }
        sceDisplayWaitVblankStart();
    }
}

/* Runs once, the first time the engine asks for the data folder. */
static void pick_game(void)
{
    struct found_game list[MAX_GAMES];
    char last[64] = "";
    int n, sel = 0, i;
    FILE *f;

    if (s_picked) {
        return;
    }
    s_picked = 1;
    n = scan_games(list, MAX_GAMES);
    if (n == 0) {
        if (ensure_fb()) {
            fill(0, 0, SCREEN_W, SCREEN_H, COL(8, 8, 12));
            text(60, 50, 4, COL(236, 226, 200), "No game found");
            text(60, 150, 2, COL(170, 165, 150), "Copy the files of a game into a folder of " DATA_ROOT);
            text(60, 190, 2, COL(170, 165, 150), "for example INDARK, JACK, INDARK2, INDARK3,");
            text(60, 230, 2, COL(170, 165, 150), "TIMEGATE or KNIGHTS, then start again.");
            text(60, SCREEN_H - 50, 2, COL(150, 150, 150), "X or O quit");
            show(s_fb[0]);
            wait_button();
        }
        sceKernelExitProcess(0);
    }
    if ((f = fopen(DATA_ROOT "/last.txt", "r")) != NULL) {
        if (fgets(last, sizeof(last), f) == NULL) {
            last[0] = '\0';
        }
        fclose(f);
        last[strcspn(last, "\r\n")] = '\0';
    }
    for (i = 0; i < n; i++) {
        if (strcmp(list[i].dir, last) == 0) {
            sel = i;
        }
    }
    if (n > 1) {
        sel = ensure_fb() ? choose_game(list, n, sel) : sel;
        if (sel < 0) {
            sceKernelExitProcess(0);
        }
    }
    snprintf(s_game_dir, sizeof(s_game_dir), "%s", list[sel].dir);
    if (strcmp(last, s_game_dir) != 0 && (f = fopen(DATA_ROOT "/last.txt", "w")) != NULL) {
        fprintf(f, "%s\n", s_game_dir);
        fclose(f);
    }
}

void backend_default_data_dir(char *out, size_t out_size)
{
    pick_game();
    snprintf(out, out_size, DATA_ROOT "/%s", s_game_dir);
}

int platform_is_already_running(const char *title)
{
    (void)title;
    return 0;
}

void platform_error_box(const char *caption, const char *message)
{
    char path[256];
    FILE *f;

    snprintf(path, sizeof(path), DATA_ROOT "/%s/error.txt", s_game_dir);
    if ((f = fopen(path, "w")) != NULL) {
        fprintf(f, "%s: %s\n", caption, message);
        fclose(f);
    }
}

int platform_video_capture(const char *path)
{
    FILE *f;
    int i;

    if (s_frame == NULL || (f = fopen(path, "wb")) == NULL) {
        return 0;
    }
    fprintf(f, "P6\n%d %d\n255\n", s_width, s_height);
    for (i = 0; i < s_width * s_height; i++) {
        fwrite(s_rgb + s_frame[i] * 3, 1, 3, f);
    }
    fclose(f);
    return 1;
}
