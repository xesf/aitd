/*
 * editor.c - the runtime editor.
 *
 * F10 opens it from any screen that polls the input: the main menu, the
 * game, a menu in the game. It takes over the window until F10 or Escape,
 * with the game's clock stopped, then puts back what it found: the picture
 * on screen, the palette, the raster target and clip, and the 3D camera,
 * so the game carries on where it was.
 *
 * It draws on a 640 x 480 screen of its own, so it opens only on hosts
 * that can show one (platform_video_set_mode): the desktop and the web.
 *
 * The viewers (ed_*.c) read the title's data directly; none of them
 * changes it yet. Tab, the number keys or a click on a tab switch between
 * them. A text field that has the keyboard takes the keys first, Escape
 * included.
 */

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
    REPEAT_EVERY = 4
};

#define s_viewers g_ed_viewers
#define VIEWER_COUNT g_ed_viewer_count

static int s_active;
static int s_current;

int editor_active(void)
{
    return s_active;
}

void editor_poll(void)
{
    if (!s_active && (g_last_scancode & 0xff) == SC_EDITOR) {
        editor_run();
    }
}

static void wait_released(void)
{
    while ((g_last_scancode & 0xff) != 0 || g_key_dir_flags != 0) {
        input_poll();
    }
}

/* One key press a call, held keys repeating; 0 when none. */
static int next_key(void)
{
    static int held;
    static u32 since, last;
    int sc = g_last_scancode & 0xff;
    u32 now = timer_get_ms();

    if (sc == 0) {
        held = 0;
        return 0;
    }
    if (sc != held) {
        held = sc;
        since = last = now;
        return sc;
    }
    if (now - since >= REPEAT_DELAY && now - last >= REPEAT_EVERY) {
        last = now;
        return sc;
    }
    return 0;
}

static void switch_to(int viewer)
{
    if (s_viewers[s_current]->close != NULL) {
        s_viewers[s_current]->close();
    }
    s_current = (viewer + VIEWER_COUNT) % VIEWER_COUNT;
    ed_use_palette(g_ed_game_palette);
    if (s_viewers[s_current]->open != NULL) {
        s_viewers[s_current]->open();
    }
}

/* The editor's own screen, when the host can show it (ed_ui.h). */
static u8 *open_screen(void)
{
    u8 *canvas = calloc((size_t)ED_WIDTH * ED_HEIGHT, 1);

    if (canvas != NULL && !platform_video_set_mode(ED_WIDTH, ED_HEIGHT)) {
        free(canvas);
        canvas = NULL;
    }
    return canvas;
}

void editor_run(void)
{
    u8 *target = presented_buffer();
    u8 *screen, *canvas;
    u8 palette[AITD_PALETTE_BYTES];
    struct raster_state raster = g_raster;
    struct r3d_view view;

    if (s_active || target == NULL || (screen = malloc(SCREEN_PIXELS)) == NULL) {
        return;
    }
    if ((canvas = open_screen()) == NULL) {
        free(screen);
        return;
    }
    s_active = 1;
    memcpy(screen, target, SCREEN_PIXELS);
    memcpy(palette, g_palette_buffer, sizeof(palette));
    memcpy(g_ed_game_palette, palette, sizeof(palette));
    r3d_view_save(&view);
    ticks_freeze();
    /* g_raster is the editor's until it closes. */
    raster_init(canvas, ED_WIDTH, ED_HEIGHT);
    wait_released();

    ed_use_palette(g_ed_game_palette);
    if (s_viewers[s_current]->open != NULL) {
        s_viewers[s_current]->open();
    }
    for (;;) {
        int sc, tab;

        /* The poll also presents the game's buffer; the host ignores it
         * while the frame is the editor's size. */
        input_poll();
        ed_input_frame();
        s_viewers[s_current]->draw();
        ed_overlays();
        platform_video_present(canvas, ED_WIDTH, ED_HEIGHT);
        sc = next_key();
        if ((tab = ed_tab_clicked()) >= 0 && tab != s_current) {
            switch_to(tab);
        }
        if (sc == SC_EDITOR) {
            break;
        } else if (ed_focus_key(sc)) {
            /* typed into a field */
        } else if (sc == SC_ESC) {
            break;
        } else if (sc == SC_TAB) {
            switch_to(s_current + 1);
        } else if (sc >= SC_1 && sc < SC_1 + VIEWER_COUNT) {
            switch_to(sc - SC_1);
        } else if (sc != 0) {
            s_viewers[s_current]->key(sc);
        }
        platform_delay(10);
    }
    /* AITD_EDITOR_CAPTURE=<path>: a PPM of the editor's last frame, for
     * unattended runs that open it with the scripted F10 (AITD_INPUT f). */
    if (getenv("AITD_EDITOR_CAPTURE") != NULL) {
        platform_video_capture(getenv("AITD_EDITOR_CAPTURE"));
    }
    if (s_viewers[s_current]->close != NULL) {
        s_viewers[s_current]->close();
    }
    wait_released();

    platform_video_set_mode(g_screen_width, g_screen_height);
    free(canvas);
    g_raster = raster;
    r3d_view_restore(&view);
    memcpy(target, screen, SCREEN_PIXELS);
    memcpy(g_palette_buffer, palette, sizeof(palette));
    palette_set_range(g_palette_buffer, 0, 256);
    free(screen);
    ticks_unfreeze();
    g_last_scancode = 0;
    g_key_dir_flags = 0;
    g_key_confirm = 0;
    s_active = 0;
}
