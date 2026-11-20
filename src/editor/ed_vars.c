/*
 * ed_vars.c - the variables viewer: the life scripts' variables
 * (VARS.ITD, g_vars) on top and the game variables (DEFINES.ITD,
 * g_defines_itd) under them, each a grid of index and value.
 *
 * A value that changed in the last second and a half is lit, so running
 * or stepping the game in the Game viewer and coming back here shows what
 * a script just set. Click a cell to select it; the fields under the grid
 * change it by steps or set it to a typed number (Enter).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "menu.h"
#include "subsystems.h"
#include "world.h"
#include "editor/ed_ui.h"

enum { COLUMNS = 7, LIT_TIME = 150, MAX_VARS = 4096 };    /* LIT_TIME in 1/100 s */

struct grid {
    const char *name;
    int first_row;
    int selected;
    char typed[16];
    s16 last[MAX_VARS];
    u32 changed[MAX_VARS];
    int seen;
};

static struct grid s_vars, s_defines;

static int get(const struct grid *g, int i)
{
    return g == &s_vars ? g_vars[i] : (s16)g_defines_itd[i];
}

static void set(const struct grid *g, int i, int v)
{
    if (g == &s_vars) {
        g_vars[i] = (s16)v;
    } else {
        g_defines_itd[i] = (u16)v;
    }
}

static void grid_draw(struct grid *g, const struct ed_box *box, int count)
{
    s16 top = ed_panel(box, g->name), y2 = (s16)(box->y2 - ed_widget_height() - 4);
    s16 cell = (s16)((box->x2 - box->x1 - 6) / COLUMNS), x = (s16)(box->x1 + 4);
    int rows = (y2 - top - 2) / ed_line(), total = (count + COLUMNS - 1) / COLUMNS, r, c, v;
    u32 now = timer_get_ms();
    char text[48];

    if (count > MAX_VARS) {
        count = MAX_VARS;
    }
    for (c = 0; c < count; c++) {
        v = get(g, c);
        if (g->seen && v != g->last[c]) {
            g->changed[c] = now;
        }
        g->last[c] = (s16)v;
    }
    g->seen = 1;

    g->first_row -= ed_wheel(box->x1, top, box->x2, y2) * 2;
    if (g->first_row > total - rows) {
        g->first_row = total - rows;
    }
    if (g->first_row < 0) {
        g->first_row = 0;
    }
    for (r = 0; r < rows; r++) {
        for (c = 0; c < COLUMNS; c++) {
            int i = (g->first_row + r) * COLUMNS + c;
            s16 cx = (s16)(x + c * cell), cy = (s16)(top + 2 + r * ed_line());
            int lit;

            if (i >= count) {
                break;
            }
            lit = g->changed[i] != 0 && now - g->changed[i] < LIT_TIME;
            if (i == g->selected) {
                ed_rect(cx, cy, (s16)(cx + cell - 3), (s16)(cy + ed_line() - 1), g_ed.select);
            }
            if (ed_click(cx, cy, (s16)(cx + cell - 3), (s16)(cy + ed_line() - 1))) {
                g->selected = i;
                g->typed[0] = '\0';
            }
            snprintf(text, sizeof(text), "%3d", i);
            ed_text(cx, (s16)(cy + 1), text, g_ed.dim);
            snprintf(text, sizeof(text), "%6d", get(g, i));
            ed_text((s16)(cx + 28), (s16)(cy + 1), text,
                    lit ? g_ed.accent : get(g, i) != 0 ? g_ed.white : g_ed.grey);
        }
    }

    if (g->selected >= 0 && g->selected < count) {
        s16 fy = (s16)(y2 + 2);

        v = get(g, g->selected);
        snprintf(text, sizeof(text), "%s %d", g == &s_vars ? "var" : "define", g->selected);
        ed_text(x, (s16)(fy + 2), text, g_ed.accent);
        if (ed_number((s16)(x + 120), fy, "", &v, -32768, 32767, 1)) {
            set(g, g->selected, v);
        }
        ed_text((s16)(x + 260), (s16)(fy + 2), "Set", g_ed.grey);
        if (ed_field((s16)(x + 292), fy, 80, g->typed, sizeof(g->typed))) {
            set(g, g->selected, atoi(g->typed));
            g->typed[0] = '\0';
        }
    } else {
        ed_text(x, (s16)(y2 + 4), "Click a value to change it.", g_ed.grey);
    }
}

static void vars_draw(void)
{
    struct ed_layout l;
    int var_count = g_vars != NULL ? (int)(g_vars_size / 2) : 0;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    if (var_count > 0) {
        grid_draw(&s_vars, &l.top, var_count);
    } else {
        ed_panel(&l.top, "VARS.ITD");
        ed_text(4, (s16)(l.top.y1 + 16), "No variables: start or load a game.", g_ed.grey);
    }
    grid_draw(&s_defines, &l.bottom, game_current()->defines_words);
    ed_bars(6, "click a value, then step it or type one  F10 back");
}

static void vars_open(void)
{
    s_vars.name = "VARS.ITD";
    s_defines.name = "DEFINES.ITD";
    s_vars.selected = s_defines.selected = -1;
}

static void vars_key(int sc)
{
    (void)sc;
}

const struct ed_viewer ed_view_vars = {
    "Vars", vars_open, NULL, vars_key, vars_draw
};
