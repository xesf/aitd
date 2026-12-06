/*
 * android.c - Android backend, through the NDK: a NativeActivity
 * (android_native_app_glue) with no Java code.
 *
 *   video   the 8 bit frame expanded to 32 bit and stretched 4:3 into the
 *           window's own buffer (ANativeWindow_lock), by the CPU
 *   input   gamepad buttons, the d-pad, the left stick and the hat through
 *           pad.c; a keyboard's keys as they are; Back is Escape
 *   sound   one mono AAudio stream at 44.1 kHz, pulled on its own thread
 *   music   MIDI from a soundfont in the game folder (midi_tsf.c)
 *
 * android_main runs on the glue's thread and calls main.c's main (built as
 * aitd_main), so the engine's loops run there unchanged; platform_poll_event
 * drains the looper. While the app is in the background it has no window:
 * presenting then waits until the window comes back, with the sound paused.
 *
 * One APK holds every game. The game data goes in the folders of the app's
 * folder on shared storage, Android/data/<package>/files/; with more than
 * one game there it asks which to play, like the Vita build.
 */

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "aitd.h"
#include "game.h"
#include "platform.h"
#include "platforms/backend.h"
#include "platforms/pad.h"

#define LOG_TAG "aitd"
#define MAX_GAMES 16

int aitd_main(int argc, char **argv);

/* The editor's 8 x 8 font (ed_font8.c), characters 32..126. */
extern const u8 g_ed_font8[95][8];

static struct android_app *s_app;
static int s_width, s_height;   /* the engine's frame */
static u32 s_palette[256];      /* RGBX in memory: 0xXXBBGGRR */
static u8 s_rgb[768];
static u8 *s_frame;
static unsigned s_pad_keys;     /* PAD_* bits from key events */
static unsigned s_pad_tapped;   /* pressed since the last poll */
static unsigned s_pad_axes;     /* and from the stick and the hat */
static float s_stick_x, s_stick_y;

#define COL(r, g, b) (0xff000000u | (u32)(b) << 16 | (u32)(g) << 8 | (u32)(r))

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

/* ---- input --------------------------------------------------------------- */

/* Gamepad buttons and the d-pad, as PAD_* bits. Back is the pad's B. */
static unsigned map_button(int32_t code)
{
    switch (code) {
    case AKEYCODE_DPAD_UP: return PAD_UP;
    case AKEYCODE_DPAD_DOWN: return PAD_DOWN;
    case AKEYCODE_DPAD_LEFT: return PAD_LEFT;
    case AKEYCODE_DPAD_RIGHT: return PAD_RIGHT;
    case AKEYCODE_DPAD_CENTER: return PAD_A;
    case AKEYCODE_BUTTON_A: return PAD_A;
    case AKEYCODE_BUTTON_B: return PAD_B;
    case AKEYCODE_BACK: return PAD_B;
    case AKEYCODE_BUTTON_X: return PAD_X;
    case AKEYCODE_BUTTON_Y: return PAD_Y;
    case AKEYCODE_BUTTON_L1: return PAD_L;
    case AKEYCODE_BUTTON_R1: return PAD_R;
    case AKEYCODE_BUTTON_START: return PAD_START;
    case AKEYCODE_BUTTON_SELECT: return PAD_SELECT;
    default: return 0;
    }
}

/* A keyboard's keys, as PC set 1 scancodes (extended keys | 0x80). */
static int map_key(int32_t code)
{
    static const u8 letters[26] = {
        0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
        0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c
    };

    if (code >= AKEYCODE_A && code <= AKEYCODE_Z) {
        return letters[code - AKEYCODE_A];
    }
    if (code >= AKEYCODE_1 && code <= AKEYCODE_9) {
        return 0x02 + (code - AKEYCODE_1);
    }
    if (code >= AKEYCODE_F1 && code <= AKEYCODE_F10) {
        return 0x3b + (code - AKEYCODE_F1);
    }
    switch (code) {
    case AKEYCODE_0: return 0x0b;
    case AKEYCODE_MINUS: return 0x0c;
    case AKEYCODE_EQUALS: return 0x0d;
    case AKEYCODE_ESCAPE: return 0x01;
    case AKEYCODE_ENTER: return 0x1c;
    case AKEYCODE_NUMPAD_ENTER: return 0x9c;
    case AKEYCODE_SPACE: return 0x39;
    case AKEYCODE_TAB: return 0x0f;
    case AKEYCODE_DEL: return 0x0e;
    case AKEYCODE_SHIFT_LEFT: return 0x2a;
    case AKEYCODE_SHIFT_RIGHT: return 0x36;
    case AKEYCODE_CTRL_LEFT: return 0x1d;
    case AKEYCODE_CTRL_RIGHT: return 0x9d;
    case AKEYCODE_ALT_LEFT: return 0x38;
    case AKEYCODE_ALT_RIGHT: return 0xb8;
    case AKEYCODE_COMMA: return 0x33;
    case AKEYCODE_PERIOD: return 0x34;
    case AKEYCODE_SLASH: return 0x35;
    case AKEYCODE_MOVE_HOME: return 0xc7;
    case AKEYCODE_MOVE_END: return 0xcf;
    case AKEYCODE_PAGE_UP: return 0xc9;
    case AKEYCODE_PAGE_DOWN: return 0xd1;
    case AKEYCODE_FORWARD_DEL: return 0xd3;
    default: return 0;
    }
}

static int32_t on_input(struct android_app *app, AInputEvent *e)
{
    (void)app;
    if (AInputEvent_getType(e) == AINPUT_EVENT_TYPE_KEY) {
        int32_t code = AKeyEvent_getKeyCode(e);
        int32_t action = AKeyEvent_getAction(e);
        unsigned button = map_button(code);
        int scancode;

        if (action != AKEY_EVENT_ACTION_DOWN && action != AKEY_EVENT_ACTION_UP) {
            return button != 0;
        }
        /* A keyboard's arrows come as d-pad keys; they walk like the pad. */
        if (button != 0) {
            if (action == AKEY_EVENT_ACTION_DOWN) {
                s_pad_keys |= button;
                s_pad_tapped |= button;
            } else {
                s_pad_keys &= ~button;
            }
            return 1;
        }
        scancode = map_key(code);
        if (scancode == 0) {
            return 0;
        }
        if (action == AKEY_EVENT_ACTION_UP || AKeyEvent_getRepeatCount(e) == 0) {
            pad_emit(action == AKEY_EVENT_ACTION_DOWN, scancode);
        }
        return 1;
    }
    if (AInputEvent_getType(e) == AINPUT_EVENT_TYPE_MOTION
        && (AInputEvent_getSource(e) & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
        float hx = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_HAT_X, 0);
        float hy = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_HAT_Y, 0);

        s_stick_x = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_X, 0);
        s_stick_y = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_Y, 0);
        s_pad_axes = (hx < -0.5f ? PAD_LEFT : 0) | (hx > 0.5f ? PAD_RIGHT : 0)
                   | (hy < -0.5f ? PAD_UP : 0) | (hy > 0.5f ? PAD_DOWN : 0);
        return 1;
    }
    return 0;
}

/* ---- the activity -------------------------------------------------------- */

static AAudioStream *s_stream;

static void on_command(struct android_app *app, int32_t cmd)
{
    (void)app;
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        if (s_stream != NULL) {
            AAudioStream_requestStart(s_stream);
        }
        break;
    case APP_CMD_TERM_WINDOW:
        if (s_stream != NULL) {
            AAudioStream_requestPause(s_stream);
        }
        break;
    default:
        break;
    }
}

/* Handles what the looper has; waits up to `ms` for the first event (-1:
 * forever). The system closing the activity ends the process. */
static void poll_looper(int ms)
{
    struct android_poll_source *source;
    int events;

    while (ALooper_pollOnce(ms, NULL, &events, (void **)&source) >= 0) {
        if (source != NULL) {
            source->process(s_app, source);
        }
        if (s_app->destroyRequested) {
            exit(0);
        }
        ms = 0;
    }
}

/* Blocks while the app has no window (in the background). */
static void wait_window(void)
{
    while (s_app->window == NULL) {
        poll_looper(-1);
    }
}

/* The engine leaves with exit(). Exiting while the activity is still up
 * makes the system start it again, so finish it first and wait until the
 * system has taken it down. */
static void finish_activity(void)
{
    int waited;

    if (s_app == NULL || s_app->destroyRequested) {
        return;
    }
    if (s_stream != NULL) {
        AAudioStream_requestStop(s_stream);
    }
    ANativeActivity_finish(s_app->activity);
    for (waited = 0; !s_app->destroyRequested && waited < 100; waited++) {
        struct android_poll_source *source;
        int events;

        while (ALooper_pollOnce(50, NULL, &events, (void **)&source) >= 0) {
            if (source != NULL) {
                source->process(s_app, source);
            }
        }
    }
}

/* ---- video --------------------------------------------------------------- */

/* Puts a w x h picture on the screen, stretched 4:3 into the middle of the
 * window. `pixel(x, y)` is its colour as 0xXXBBGGRR. */
#define BLIT(w, h, pixel)                                                           \
    do {                                                                            \
        ANativeWindow_Buffer buf;                                                   \
        int win_w, win_h, out_w, out_h, out_x, out_y, x, y;                         \
        static int columns[8192];                                                   \
                                                                                    \
        wait_window();                                                              \
        win_w = ANativeWindow_getWidth(s_app->window);                              \
        win_h = ANativeWindow_getHeight(s_app->window);                             \
        if (win_w <= 0 || win_h <= 0 || win_w > 8192) {                             \
            break;                                                                  \
        }                                                                           \
        ANativeWindow_setBuffersGeometry(s_app->window, win_w, win_h,               \
                                         WINDOW_FORMAT_RGBX_8888);                  \
        if (ANativeWindow_lock(s_app->window, &buf, NULL) != 0) {                   \
            break;                                                                  \
        }                                                                           \
        out_h = buf.height;                                                         \
        out_w = out_h * 4 / 3;                                                      \
        if (out_w > buf.width) {                                                    \
            out_w = buf.width;                                                      \
            out_h = out_w * 3 / 4;                                                  \
        }                                                                           \
        out_x = (buf.width - out_w) / 2;                                            \
        out_y = (buf.height - out_h) / 2;                                           \
        for (x = 0; x < out_w; x++) {                                               \
            columns[x] = x * (w) / out_w;                                           \
        }                                                                           \
        for (y = 0; y < buf.height; y++) {                                          \
            u32 *out = (u32 *)buf.bits + (size_t)y * buf.stride;                    \
            int sy = (y - out_y) * (h) / out_h;                                     \
                                                                                    \
            if (y < out_y || y >= out_y + out_h) {                                  \
                memset(out, 0, (size_t)buf.width * 4);                              \
                continue;                                                           \
            }                                                                       \
            memset(out, 0, (size_t)out_x * 4);                                      \
            for (x = 0; x < out_w; x++) {                                           \
                out[out_x + x] = (pixel(columns[x], sy));                           \
            }                                                                       \
            memset(out + out_x + out_w, 0, (size_t)(buf.width - out_x - out_w) * 4); \
        }                                                                           \
        ANativeWindow_unlockAndPost(s_app->window);                                 \
    } while (0)

int platform_video_init(const char *title, int width, int height)
{
    int i;

    (void)title;
    s_frame = calloc((size_t)width * height, 1);
    if (s_frame == NULL) {
        return 0;
    }
    s_width = width;
    s_height = height;
    for (i = 0; i < 256; i++) {
        s_palette[i] = COL(i, i, i);
    }
    wait_window();
    return 1;
}

/* Any size: the frame is stretched to the window anyway. */
int platform_video_set_mode(int width, int height)
{
    u8 *frame;

    if (width <= 0 || height <= 0 || (frame = calloc((size_t)width * height, 1)) == NULL) {
        return 0;
    }
    free(s_frame);
    s_frame = frame;
    s_width = width;
    s_height = height;
    return 1;
}

void platform_video_shutdown(void)
{
    free(s_frame);
    s_frame = NULL;
}

void platform_video_set_palette(const u8 *palette)
{
    int i;

    memcpy(s_rgb, palette, sizeof(s_rgb));
    for (i = 0; i < 256; i++) {
        s_palette[i] = COL(palette[i * 3], palette[i * 3 + 1], palette[i * 3 + 2]);
    }
}

#define FRAME_PIXEL(x, y) s_palette[s_frame[(size_t)(y) * s_width + (x)]]

void platform_video_present(const u8 *indexed_pixels, int width, int height)
{
    if (s_frame == NULL || width != s_width || height != s_height) {
        return;
    }
    memcpy(s_frame, indexed_pixels, (size_t)width * height);
    BLIT(s_width, s_height, FRAME_PIXEL);
}

void platform_set_icon(const char *resource_name)
{
    (void)resource_name;
}

void platform_set_cursor(int cursor_id)
{
    (void)cursor_id;
}

/* The buttons down now, and those pressed and let go since the last call:
 * a tap shorter than a frame still reaches one poll. */
static unsigned pad_buttons(void)
{
    unsigned mask = s_pad_keys | s_pad_axes | s_pad_tapped;

    s_pad_tapped = 0;
    return mask;
}

int platform_poll_event(struct platform_event *out)
{
    poll_looper(0);
    pad_update(pad_buttons(), (int)(s_stick_x * 32767.0f), (int)(s_stick_y * 32767.0f),
               pad_emit);
    if (s_event_head == s_event_tail) {
        return 0;
    }
    *out = s_events[s_event_head];
    s_event_head = (s_event_head + 1) % EVENT_QUEUE_SIZE;
    return 1;
}

u32 platform_get_ticks(void)
{
    static struct timespec start;
    struct timespec now;

    if (start.tv_sec == 0 && start.tv_nsec == 0) {
        clock_gettime(CLOCK_MONOTONIC, &start);
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (u32)((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000);
}

void platform_delay(u32 milliseconds)
{
    usleep(milliseconds * 1000);
}

/* ---- audio --------------------------------------------------------------- */

static aaudio_data_callback_result_t audio_cb(AAudioStream *stream, void *user, void *data,
                                              int32_t frames)
{
    (void)stream;
    (void)user;
    mixer_render((short *)data, frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

int backend_audio_open(void)
{
    AAudioStreamBuilder *b;

    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) {
        return 0;
    }
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(b, 1);
    AAudioStreamBuilder_setSampleRate(b, MIXER_RATE);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(b, audio_cb, NULL);
    if (AAudioStreamBuilder_openStream(b, &s_stream) != AAUDIO_OK) {
        AAudioStreamBuilder_delete(b);
        s_stream = NULL;
        return 0;
    }
    AAudioStreamBuilder_delete(b);
    AAudioStream_requestStart(s_stream);
    return 1;
}

void backend_audio_close(void)
{
    if (s_stream != NULL) {
        AAudioStream_requestStop(s_stream);
        AAudioStream_close(s_stream);
        s_stream = NULL;
    }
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

/* ---- game chooser -------------------------------------------------------- */

struct found_game {
    int id;                 /* enum game_id, to order the list */
    char dir[64];           /* the folder under the data root */
    char label[96];
};

#define MENU_W 640
#define MENU_H 480

static u32 s_menu[MENU_W * MENU_H];
static char s_root[512];
static char s_game_dir[64];
static int s_picked;

static const char *data_root(void)
{
    if (s_root[0] == '\0') {
        const char *dir = s_app->activity->externalDataPath;

        if (dir == NULL) {
            dir = s_app->activity->internalDataPath;
        }
        snprintf(s_root, sizeof(s_root), "%s", dir != NULL ? dir : ".");
        mkdir(s_root, 0777);
    }
    return s_root;
}

static int path_exists(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0;
}

static int found_before(const struct found_game *a, const struct found_game *b)
{
    return a->id != b->id ? a->id < b->id : strcmp(a->dir, b->dir) < 0;
}

/* Every folder of the data root that holds a game's marker file, in game
 * order. */
static int scan_games(struct found_game *list, int max)
{
    DIR *dir = opendir(data_root());
    struct dirent *entry;
    int n = 0;

    if (dir == NULL) {
        return 0;
    }
    while (n < max && (entry = readdir(dir)) != NULL) {
        char path[768];
        int id;

        if (entry->d_name[0] == '.' || strlen(entry->d_name) >= sizeof(list[0].dir)) {
            continue;
        }
        snprintf(path, sizeof(path), "%s/%s", data_root(), entry->d_name);
        if (!platform_is_directory(path)) {
            continue;
        }
        for (id = GAME_AITD1; id <= GAME_TIMEGATE; id++) {
            const struct game_profile *p = game_profile_by_id((enum game_id)id);
            struct found_game *g = &list[n];
            int j;

            snprintf(path, sizeof(path), "%s/%s/%s", data_root(), entry->d_name, p->marker_file);
            if (!path_exists(path)) {
                continue;
            }
            g->id = id;
            snprintf(g->dir, sizeof(g->dir), "%s", entry->d_name);
            snprintf(g->label, sizeof(g->label), "%s", p->name);
            if (id == GAME_TIMEGATE) {
                snprintf(path, sizeof(path), "%s/%s/640", data_root(), entry->d_name);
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
    closedir(dir);
    return n;
}

static void fill(int x, int y, int w, int h, u32 colour)
{
    int i, j;

    for (j = y; j < y + h && j < MENU_H; j++) {
        for (i = x; i < x + w && i < MENU_W; i++) {
            s_menu[j * MENU_W + i] = colour;
        }
    }
}

static void text(int x, int y, int scale, u32 colour, const char *s)
{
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

                        if (px >= 0 && px < MENU_W && py >= 0 && py < MENU_H) {
                            s_menu[py * MENU_W + px] = colour;
                        }
                    }
                }
            }
        }
    }
}

#define MENU_PIXEL(x, y) s_menu[(y) * MENU_W + (x)]

static void show_menu(void)
{
    BLIT(MENU_W, MENU_H, MENU_PIXEL);
}

static void draw_menu(const struct found_game *list, int n, int sel)
{
    int i;

    fill(0, 0, MENU_W, MENU_H, COL(8, 8, 12));
    text(40, 36, 3, COL(236, 226, 200), "Choose a game");
    for (i = 0; i < n; i++) {
        int y = 110 + i * 36;

        if (i == sel) {
            fill(30, y - 8, MENU_W - 60, 32, COL(60, 52, 30));
        }
        text(46, y, 2, i == sel ? COL(255, 240, 160) : COL(170, 165, 150), list[i].label);
    }
    text(40, MENU_H - 60, 1, COL(120, 120, 120), list[sel].dir);
    text(40, MENU_H - 36, 2, COL(150, 150, 150), "Up/Down choose  A play  B quit");
    show_menu();
}

/* The buttons pressed since the last call. */
static unsigned pad_pressed(void)
{
    static unsigned held = ~0u;
    unsigned now, press;

    poll_looper(16);
    now = pad_buttons();
    if (s_stick_y < -0.5f) now |= PAD_UP;
    if (s_stick_y > 0.5f) now |= PAD_DOWN;
    press = now & ~held;
    held = now;
    return press;
}

/* Returns the chosen entry, or -1 to quit. */
static int choose_game(const struct found_game *list, int n, int sel)
{
    /* Drawn every pass: the window may have come back from the background. */
    for (;;) {
        unsigned press = pad_pressed();

        if (press & PAD_UP) {
            sel = (sel + n - 1) % n;
        }
        if (press & PAD_DOWN) {
            sel = (sel + 1) % n;
        }
        if (press & (PAD_A | PAD_START)) {
            return sel;
        }
        if (press & PAD_B) {
            return -1;
        }
        draw_menu(list, n, sel);
    }
}

static void no_game(void)
{
    char line[160];
    const char *root = data_root();
    size_t len = strlen(root);

    __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "no game found in %s", root);
    fill(0, 0, MENU_W, MENU_H, COL(8, 8, 12));
    text(40, 36, 3, COL(236, 226, 200), "No game found");
    text(40, 110, 1, COL(170, 165, 150), "Copy the files of each game into its own folder of");
    /* The path is long: show its tail, from Android/. */
    snprintf(line, sizeof(line), "%s", len > 70 ? root + len - 70 : root);
    if (strstr(root, "Android/") != NULL) {
        snprintf(line, sizeof(line), "%s", strstr(root, "Android/"));
    }
    text(40, 130, 1, COL(236, 226, 200), line);
    text(40, 150, 1, COL(170, 165, 150), "for example INDARK, JACK, INDARK2, INDARK3, TIMEGATE");
    text(40, 170, 1, COL(170, 165, 150), "or KNIGHTS, then start again.");
    text(40, MENU_H - 36, 2, COL(150, 150, 150), "A or B quit");
    for (;;) {
        show_menu();
        if (pad_pressed() & (PAD_A | PAD_B | PAD_START)) {
            break;
        }
    }
}

/* Runs once, the first time the engine asks for the data folder. */
static void pick_game(void)
{
    struct found_game list[MAX_GAMES];
    char last[64] = "", path[768];
    int n, sel = 0, i;
    FILE *f;

    if (s_picked) {
        return;
    }
    s_picked = 1;
    n = scan_games(list, MAX_GAMES);
    if (n == 0) {
        no_game();
        exit(0);
    }
    snprintf(path, sizeof(path), "%s/last.txt", data_root());
    if ((f = fopen(path, "r")) != NULL) {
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
        sel = choose_game(list, n, sel);
        if (sel < 0) {
            exit(0);
        }
    }
    snprintf(s_game_dir, sizeof(s_game_dir), "%s", list[sel].dir);
    if (strcmp(last, s_game_dir) != 0 && (f = fopen(path, "w")) != NULL) {
        fprintf(f, "%s\n", s_game_dir);
        fclose(f);
    }
    /* The engine sees the buttons from here on: drop the one that chose. */
    s_pad_keys = s_pad_axes = s_pad_tapped = 0;
    s_stick_x = s_stick_y = 0.0f;
}

void backend_default_data_dir(char *out, size_t out_size)
{
    pick_game();
    snprintf(out, out_size, "%s/%s", data_root(), s_game_dir);
}

/* ---- the rest ------------------------------------------------------------ */

int platform_is_already_running(const char *title)
{
    (void)title;
    return 0;
}

void platform_error_box(const char *caption, const char *message)
{
    char path[768];
    FILE *f;

    __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "%s: %s", caption, message);
    snprintf(path, sizeof(path), "%s/%s/error.txt", data_root(), s_game_dir);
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

/* stdout and stderr go to logcat. */
static void *log_thread(void *arg)
{
    int *fds = arg;
    char line[512];
    FILE *in = fdopen(fds[0], "r");

    while (in != NULL && fgets(line, sizeof(line), in) != NULL) {
        __android_log_write(ANDROID_LOG_INFO, LOG_TAG, line);
    }
    return NULL;
}

void android_main(struct android_app *app)
{
    static int fds[2];
    static char *argv[] = { "aitd", NULL };
    pthread_t t;

    s_app = app;
    app->onAppCmd = on_command;
    app->onInputEvent = on_input;
    if (pipe(fds) == 0) {
        setvbuf(stdout, NULL, _IOLBF, 0);
        setvbuf(stderr, NULL, _IONBF, 0);
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        pthread_create(&t, NULL, log_thread, fds);
    }
    atexit(finish_activity);
    if (chdir(data_root()) != 0) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "cannot enter %s", data_root());
    }
    aitd_main(1, argv);
    /* The engine keeps its state in globals: a new start needs a new
     * process. */
    exit(0);
}
