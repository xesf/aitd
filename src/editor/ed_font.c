/*
 * ed_font.c - the font viewer: the title's font (ITD_RESS, see the
 * profile's font_entry), every character from 32 to 255 in a grid at the
 * bottom (click one), the selected one enlarged in the view, and its
 * advance and the font's height beside it.
 */

#include <stdio.h>
#include <string.h>

#include "aitd.h"
#include "font.h"
#include "raster.h"
#include "game.h"
#include "editor/ed_ui.h"
#include "editor/project.h"

enum { FIRST = 32, LAST = 255, COLUMNS = 32, ZOOM = 9, CELL = 24 };

static int s_char = 'A';

static void font_key(int sc)
{
    if (game_is_project() && project_dir() != NULL) {
        ed_project_font_key(sc);
        return;
    }
    int c = s_char;

    switch (sc) {
    case ED_KEY_LEFT: c--; break;
    case ED_KEY_RIGHT: c++; break;
    case ED_KEY_UP: c -= COLUMNS; break;
    case ED_KEY_DOWN: c += COLUMNS; break;
    default: break;
    }
    if (c >= FIRST && c <= LAST) {
        s_char = c;
    }
}

static void enlarged(s16 left, s16 top)
{
    u8 cell[CELL * CELL];
    char text[2];
    int x, y;

    text[0] = (char)s_char;
    text[1] = '\0';
    memset(cell, g_ed.black, sizeof(cell));
    ed_text_game(-100, -100, " ", g_ed.white);    /* binds the font in white */
    font_draw_string(cell, CELL, CELL, 2, 2 + font_ascent(), text);
    for (y = 0; y < CELL; y++) {
        for (x = 0; x < CELL; x++) {
            ed_rect((s16)(left + x * ZOOM), (s16)(top + y * ZOOM),
                    (s16)(left + x * ZOOM + ZOOM - 1), (s16)(top + y * ZOOM + ZOOM - 1),
                    cell[y * CELL + x]);
        }
    }
}

static void font_draw(void)
{
    if (game_is_project() && project_dir() != NULL) {
        ed_project_font_draw(3);
        return;
    }
    struct ed_layout l;
    char line[64];
    s16 top, col, pitch, y;
    int c;

    ed_layout(&l);
    ed_clear(g_ed.dim);

    ed_rect(l.view.x1, l.view.y1, l.view.x2, l.view.y2, g_ed.black);
    enlarged((s16)(l.view.x1 + (320 - CELL * ZOOM) / 2), (s16)(l.view.y1 + (240 - CELL * ZOOM) / 2));

    y = (s16)(ed_panel(&l.side, "Character") + 4);
    snprintf(line, sizeof(line), "code %d (0x%02x)", s_char, s_char);
    ed_text((s16)(l.side.x1 + 4), y, line, g_ed.white);
    snprintf(line, sizeof(line), "advance %d", font_glyph_advance((u8)s_char));
    ed_text((s16)(l.side.x1 + 4), (s16)(y + ed_line()), line, g_ed.grey);
    snprintf(line, sizeof(line), "font height %d, ascent %d", font_height(), font_ascent());
    ed_text((s16)(l.side.x1 + 4), (s16)(y + 2 * ed_line()), line, g_ed.grey);
    ed_text((s16)(l.side.x1 + 4), (s16)(y + 4 * ed_line()), "Sample:", g_ed.grey);
    ed_text_game((s16)(l.side.x1 + 4), (s16)(y + 5 * ed_line()),
                 "The quick brown fox jumps", g_ed.white);
    ed_text_game((s16)(l.side.x1 + 4), (s16)(y + 5 * ed_line() + ed_line_game()),
                 "over the lazy dog. 0123456789", g_ed.white);

    top = (s16)(ed_panel(&l.bottom, "Characters 32 to 255") + 4);
    col = (s16)((l.bottom.x2 - l.bottom.x1 - 8) / COLUMNS);
    pitch = (s16)((l.bottom.y2 - top) / ((LAST - FIRST) / COLUMNS + 1));
    for (c = FIRST; c <= LAST; c++) {
        char text[2];
        s16 x = (s16)(l.bottom.x1 + 6 + ((c - FIRST) % COLUMNS) * col);
        s16 cy = (s16)(top + ((c - FIRST) / COLUMNS) * pitch);

        text[0] = (char)c;
        text[1] = '\0';

        if (c == s_char) {
            ed_rect((s16)(x - 2), (s16)(cy - 1), (s16)(x + col - 3), (s16)(cy + pitch - 2),
                    g_ed.select);
        }
        if (ed_click((s16)(x - 2), (s16)(cy - 1), (s16)(x + col - 3), (s16)(cy + pitch - 2))) {
            s_char = c;
        }
        ed_text_game(x, cy, text, c == s_char ? g_ed.accent : g_ed.white);
    }
    ed_bars(3, "Arrows or click: character  Tab next  F10 back");
}

const struct ed_viewer ed_view_fonts = {
    "Font", NULL, NULL, font_key, font_draw
};
