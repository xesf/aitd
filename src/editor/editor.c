/*
 * editor.c - the runtime editor.
 *
 * F10 opens it from any screen that polls the input: the main menu, the
 * game, a menu in the game. It draws on a 640 x 480 screen of its own, so
 * it opens only on hosts that can show one (platform_video_set_mode): the
 * desktop and the web.
 *
 * It opens with the game stopped. The Game viewer can let the game run
 * under it (F5) or step it one frame (F6): the editor then gives control
 * back to the game, and every input poll of the game draws one frame of
 * the editor before the game goes on. Keys go to the game while it runs,
 * all but F5, F6 and F10; the mouse stays the editor's. Only the Game
 * viewer runs the game, and another viewer stops it.
 *
 * Every frame the editor draws with its own raster target and 3D camera
 * and gives the game's back, so the game carries on where it was. F10, or
 * Escape while the game is stopped, closes it and puts back the frame size
 * and the game's palette.
 *
 * Tab, the number keys or a click on a tab switch viewers while the game
 * is stopped. A text field that has the keyboard takes the keys first,
 * Escape included.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "anim.h"
#include "menu.h"
#include "palette.h"
#include "platform.h"
#include "r3d.h"
#include "raster.h"
#include "subsystems.h"
#include "editor/editor.h"
#include "editor/ed_ui.h"

enum {
    REPEAT_DELAY = 30,      /* 1/100 s before a held key repeats */
    REPEAT_EVERY = 4,
    SC_RUN = 0x3f,          /* F5 */
    SC_STEP = 0x40          /* F6 */
};

#define s_viewers g_ed_viewers
#define VIEWER_COUNT g_ed_viewer_count

static int s_open;
static int s_inside;            /* in editor_poll: the editor's own polls skip it */
static int s_running;           /* the game runs under the editor */
static int s_step;              /* run one frame, then stop */
static int s_froze;             /* the editor stopped the game's clock */
static int s_current;
static int s_request = -1;      /* a viewer to switch to after the frame */
static int s_held;              /* the key held, for next_key */
static u32 s_held_since, s_held_last;
static int s_f10_was_down;      /* F10 opens on a press, not while held */
static u8 *s_canvas;

int editor_active(void)
{
    return s_open;
}

int ed_running(void)
{
    return s_running;
}

void ed_run(int on)
{
    s_running = on;
    if (on && s_froze) {
        ticks_unfreeze();
        s_froze = 0;
    } else if (!on && !g_ticks_frozen) {
        ticks_freeze();
        s_froze = 1;
    }
}

void ed_step(void)
{
    ed_run(1);
    s_step = 1;
}

void ed_show(const struct ed_viewer *viewer)
{
    int i;

    for (i = 0; i < VIEWER_COUNT; i++) {
        if (s_viewers[i] == viewer) {
            s_request = i;
        }
    }
}

/* One key press a call, held keys repeating; 0 when none. */
static int next_key(void)
{
    int sc = g_last_scancode & 0xff;
    u32 now = timer_get_ms();

    if (sc == 0) {
        s_held = 0;
        return 0;
    }
    if (sc != s_held) {
        s_held = sc;
        s_held_since = s_held_last = now;
        return sc;
    }
    if (sc != SC_EDITOR && now - s_held_since >= REPEAT_DELAY
        && now - s_held_last >= REPEAT_EVERY) {
        s_held_last = now;
        return sc;
    }
    return 0;
}

static void switch_to(int viewer)
{
    viewer = (viewer + VIEWER_COUNT) % VIEWER_COUNT;
    if (viewer == s_current) {
        return;
    }
    if (s_running) {
        ed_run(0);
    }
    if (s_viewers[s_current]->close != NULL) {
        s_viewers[s_current]->close();
    }
    s_current = viewer;
    ed_use_palette(g_ed_game_palette);
    if (s_viewers[s_current]->open != NULL) {
        s_viewers[s_current]->open();
    }
}

static int open_editor(void)
{
    s_canvas = calloc((size_t)ED_WIDTH * ED_HEIGHT, 1);
    if (s_canvas == NULL) {
        return 0;
    }
    if (!platform_video_set_mode(ED_WIDTH, ED_HEIGHT)) {
        free(s_canvas);
        s_canvas = NULL;
        return 0;
    }
    s_open = 1;
    s_running = 0;
    s_step = 0;
    s_froze = 0;
    s_held = SC_EDITOR;         /* the F10 that opened it */
    s_held_since = s_held_last = timer_get_ms();
    memcpy(g_ed_game_palette, g_palette_buffer, sizeof(g_ed_game_palette));
    ed_run(0);
    ed_use_palette(g_ed_game_palette);
    if (s_viewers[s_current]->open != NULL) {
        s_viewers[s_current]->open();
    }
    return 1;
}

static void close_editor(void)
{
    /* AITD_EDITOR_CAPTURE=<path>: a PPM of the editor's last frame, for
     * unattended runs that open it with the scripted F10 (AITD_INPUT f). */
    if (getenv("AITD_EDITOR_CAPTURE") != NULL) {
        platform_video_capture(getenv("AITD_EDITOR_CAPTURE"));
    }
    if (s_viewers[s_current]->close != NULL) {
        s_viewers[s_current]->close();
    }
    platform_video_set_mode(g_screen_width, g_screen_height);
    free(s_canvas);
    s_canvas = NULL;
    memcpy(g_palette_buffer, g_ed_game_palette, sizeof(g_ed_game_palette));
    palette_set_range(g_palette_buffer, 0, 256);
    if (s_froze) {
        ticks_unfreeze();
        s_froze = 0;
    }
    s_open = 0;
    s_running = 0;
    s_f10_was_down = 1;
    g_last_scancode = 0;
    g_key_dir_flags = 0;
    g_key_confirm = 0;
}

/* Draws one frame of the editor and answers its input. The game's raster
 * target and 3D camera are kept and put back. */
static void frame(void)
{
    struct raster_state raster = g_raster;
    struct r3d_view view;
    int sc, tab;

    r3d_view_save(&view);
    raster_init(s_canvas, ED_WIDTH, ED_HEIGHT);
    ed_input_frame();
    s_viewers[s_current]->draw();
    ed_overlays();
    platform_video_present(s_canvas, ED_WIDTH, ED_HEIGHT);
    g_raster = raster;
    r3d_view_restore(&view);

    sc = next_key();
    if ((tab = ed_tab_clicked()) >= 0) {
        s_request = tab;
    }
    if (s_request >= 0) {
        switch_to(s_request);
        s_request = -1;
    }
    if (sc == SC_EDITOR) {
        close_editor();
    } else if (sc == SC_RUN && s_current == 0) {
        ed_run(!s_running);
        g_last_scancode = 0;    /* not the game's */
    } else if (sc == SC_STEP && s_current == 0) {
        ed_step();
        g_last_scancode = 0;
    } else if (s_running) {
        /* the other keys are the game's */
    } else if (ed_focus_key(sc)) {
        /* typed into a field */
    } else if (sc == SC_ESC) {
        close_editor();
    } else if (sc == SC_TAB) {
        switch_to(s_current + 1);
    } else if (sc >= SC_1 && sc < SC_1 + VIEWER_COUNT) {
        switch_to(sc - SC_1);
    } else if (sc != 0) {
        s_viewers[s_current]->key(sc);
    }
}

void editor_poll(void)
{
    if (s_inside) {
        return;
    }
    if (!s_open) {
        int down = (g_last_scancode & 0xff) == SC_EDITOR;
        int pressed = down && !s_f10_was_down;

        s_f10_was_down = down;
        if (!pressed || presented_buffer() == NULL || !open_editor()) {
            return;
        }
    }
    s_inside = 1;
    if (s_step) {
        s_step = 0;
        ed_run(0);
    }
    frame();
    /* Stopped: the editor keeps control until the game runs again. */
    while (s_open && !s_running) {
        input_poll();
        frame();
        platform_delay(10);
    }
    s_inside = 0;
}

void editor_run(void)
{
    if (!s_open && open_editor()) {
        editor_poll();
    }
}
