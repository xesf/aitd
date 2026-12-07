/*
 * ed_ptext.c - the texts and font viewers of a project (docs/projects.md):
 * its texts.txt and font.png, kept by ed_floor with the rest of the
 * project and saved and built with the same buttons. A game reads both
 * when it starts, so Build and play after a change starts it again.
 *
 * Texts: every record with its id; the selected one's text to change, a
 * new record with the next id, and deleting one.
 *
 * Font: characters 32 to 255 in a grid at the bottom, drawn from the
 * project's glyphs; the selected one large in the view, where a click
 * sets or clears a pixel and a drag goes on doing the same; the glyph
 * size, a sample line, and clearing a glyph at the side.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "raster.h"
#include "editor/ed_ui.h"
#include "editor/kit.h"
#include "editor/project.h"
#include "editor/writer.h"

/* ---- texts ------------------------------------------------------------- */

static int s_text_row, s_text_first;
static char s_edit[256];
static int s_edit_of = -1;

static void text_row(int index, char *out, size_t size)
{
    const struct wr_text_record *r = &ed_texts()->records[index];

    snprintf(out, size, "%5d  %s", r->id, r->text != NULL ? r->text : "");
}

static void delete_text(struct wr_text_table *t, int i)
{
    free(t->records[i].text);
    /* what followed it (its line end) goes to the record before */
    if (i > 0) {
        free(t->records[i].after);
    } else {
        free(t->before);
        t->before = t->records[i].after;
    }
    memmove(&t->records[i], &t->records[i + 1], sizeof(*t->records) * (size_t)(t->count - i - 1));
    t->count--;
    ed_texts_changed();
}

static int add_text(struct wr_text_table *t)
{
    struct wr_text_record *bigger;
    int id = 0, i;

    for (i = 0; i < t->count; i++) {
        id = t->records[i].id >= id ? t->records[i].id + 1 : id;
    }
    bigger = realloc(t->records, sizeof(*bigger) * (size_t)(t->count + 1));
    if (bigger == NULL) {
        return -1;
    }
    t->records = bigger;
    if (t->count > 0 && t->records[t->count - 1].after != NULL
        && t->records[t->count - 1].after[0] == '\0') {
        free(t->records[t->count - 1].after);
        t->records[t->count - 1].after = malloc(3);
        if (t->records[t->count - 1].after != NULL) {
            strcpy(t->records[t->count - 1].after, "\r\n");
        }
    }
    t->records[t->count].id = id;
    t->records[t->count].text = calloc(1, 1);
    t->records[t->count].after = malloc(3);
    if (t->records[t->count].after != NULL) {
        strcpy(t->records[t->count].after, "\r\n");
    }
    t->count++;
    ed_texts_changed();
    return t->count - 1;
}

void ed_project_texts_draw(int tab)
{
    struct ed_layout l;
    struct wr_text_table *t;
    struct wr_text_record *r;
    s16 y, x;
    int i;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    if (ed_floor() == NULL || (t = ed_texts()) == NULL) {
        ed_text(8, (s16)(ed_top() + 8), ed_floor_status(), g_ed.accent);
        ed_bars(tab, "Tab next  F10 back");
        return;
    }
    y = ed_panel(&l.top, "texts.txt: id and text");
    if (s_text_row >= t->count) {
        s_text_row = t->count - 1;
    }
    ed_list(l.top.x1, y, l.top.x2, l.top.y2, t->count, &s_text_row, &s_text_first, text_row);

    y = (s16)(ed_panel(&l.bottom, ed_floor_dirty() ? "Record: changed" : "Record") + 4);
    x = (s16)(l.bottom.x1 + 4);
    if (s_text_row >= 0 && s_text_row < t->count) {
        char line[48];

        r = &t->records[s_text_row];
        if (s_edit_of != s_text_row) {
            snprintf(s_edit, sizeof(s_edit), "%s", r->text != NULL ? r->text : "");
            s_edit_of = s_text_row;
        }
        snprintf(line, sizeof(line), "id %d", r->id);
        ed_text(x, (s16)(y + 2), line, g_ed.accent);
        ed_field((s16)(x + 72), y, (s16)(l.bottom.x2 - x - 80), s_edit, sizeof(s_edit));
        if (strcmp(s_edit, r->text != NULL ? r->text : "") != 0) {
            char *copy = malloc(strlen(s_edit) + 1);

            if (copy != NULL) {
                strcpy(copy, s_edit);
                free(r->text);
                r->text = copy;
                ed_texts_changed();
            }
        }
        y = (s16)(y + ed_widget_height() + 4);
        ed_text_game(x, y, r->text != NULL ? r->text : "", g_ed.white);
        y = (s16)(y + ed_line_game() + 6);
    }
    if (ed_button(x, y, "New text") && (i = add_text(t)) >= 0) {
        s_text_row = i;
        s_edit_of = -1;
        ed_list_follow(&s_text_row);
    }
    if (ed_button((s16)(x + 80), y, "Delete") && s_text_row >= 0 && s_text_row < t->count) {
        delete_text(t, s_text_row);
        s_edit_of = -1;
    }
    y = (s16)(y + ed_widget_height() + 8);
    ed_floor_buttons(x, y);
    ed_text(x, (s16)(l.bottom.y2 - ed_line()), ed_floor_status(), g_ed.accent);
    ed_bars(tab, "click a text, change it in the field  Build and play starts the game again");
}

void ed_project_texts_key(int sc)
{
    struct wr_text_table *t = ed_floor() != NULL ? ed_texts() : NULL;

    if (t != NULL) {
        ed_list_key(sc, &s_text_row, t->count, 10);
    }
}

/* ---- font -------------------------------------------------------------- */

static int s_char = 'A';
static int s_painting, s_paint_value, s_last_x, s_last_y;

/* A string in the project's glyphs, `zoom` pixels a pixel. */
static void glyphs(s16 x, s16 y, const char *text, int zoom, u8 colour)
{
    int cw, ch, gx, gy;
    const u8 *cells = ed_font(&cw, &ch);

    for (; cells != NULL && *text != '\0'; text++) {
        int c = (u8)*text - 32, width = 0;

        if (c < 0 || c >= KIT_FONT_CHARS) {
            continue;
        }
        for (gy = 0; gy < ch; gy++) {
            for (gx = 0; gx < cw; gx++) {
                if (cells[(c * ch + gy) * cw + gx]) {
                    ed_rect((s16)(x + gx * zoom), (s16)(y + gy * zoom),
                            (s16)(x + gx * zoom + zoom - 1), (s16)(y + gy * zoom + zoom - 1), colour);
                    width = gx + 1 > width ? gx + 1 : width;
                }
            }
        }
        x = (s16)(x + ((width > 0 ? width : 2) + 1) * zoom);
    }
}

void ed_project_font_draw(int tab)
{
    struct ed_layout l;
    int cw, ch, zoom, gx, gy, c, cols = 32, w, h;
    u8 *cells;
    s16 x, y, x0, y0, cell_w, cell_h;
    char line[64];

    ed_layout(&l);
    ed_clear(g_ed.dim);
    if (ed_floor() == NULL || (cells = ed_font(&cw, &ch)) == NULL) {
        ed_text(8, (s16)(ed_top() + 8), ed_floor_status(), g_ed.accent);
        ed_bars(tab, "Tab next  F10 back");
        return;
    }

    /* the glyph, large */
    ed_rect(l.view.x1, l.view.y1, l.view.x2, l.view.y2, g_ed.black);
    w = l.view.x2 - l.view.x1 - 16;
    h = l.view.y2 - l.view.y1 - 16;
    zoom = w / cw < h / ch ? w / cw : h / ch;
    x0 = (s16)(l.view.x1 + (l.view.x2 - l.view.x1 + 1 - cw * zoom) / 2);
    y0 = (s16)(l.view.y1 + (l.view.y2 - l.view.y1 + 1 - ch * zoom) / 2);
    c = s_char - 32;
    for (gy = 0; gy < ch; gy++) {
        for (gx = 0; gx < cw; gx++) {
            u8 lit = cells[(c * ch + gy) * cw + gx];

            ed_rect((s16)(x0 + gx * zoom), (s16)(y0 + gy * zoom), (s16)(x0 + gx * zoom + zoom - 2),
                    (s16)(y0 + gy * zoom + zoom - 2), lit ? g_ed.white : g_ed.dim);
        }
    }
    if (ed_click(x0, y0, (s16)(x0 + cw * zoom - 1), (s16)(y0 + ch * zoom - 1))) {
        gx = (g_ed_mouse.x - x0) / zoom;
        gy = (g_ed_mouse.y - y0) / zoom;
        s_paint_value = !cells[(c * ch + gy) * cw + gx];
        s_painting = 1;
        s_last_x = gx;
        s_last_y = gy;
    }
    if (!g_ed_mouse.held) {
        s_painting = 0;
    }
    if (s_painting) {
        int tx = (g_ed_mouse.x - x0) / zoom, ty = (g_ed_mouse.y - y0) / zoom, steps, k;

        /* every pixel from the last one, so a quick drag leaves no gaps */
        steps = abs(tx - s_last_x) > abs(ty - s_last_y) ? abs(tx - s_last_x) : abs(ty - s_last_y);
        for (k = 0; k <= steps; k++) {
            gx = s_last_x + (steps ? (tx - s_last_x) * k / steps : 0);
            gy = s_last_y + (steps ? (ty - s_last_y) * k / steps : 0);
            if (gx >= 0 && gx < cw && gy >= 0 && gy < ch
                && cells[(c * ch + gy) * cw + gx] != s_paint_value) {
                cells[(c * ch + gy) * cw + gx] = (u8)s_paint_value;
                ed_font_changed();
            }
        }
        s_last_x = tx;
        s_last_y = ty;
    }

    /* the side: the character, the size, a sample */
    x = (s16)(l.side.x1 + 4);
    y = (s16)(ed_panel(&l.side, ed_floor_dirty() ? "font.png: changed" : "font.png") + 4);
    snprintf(line, sizeof(line), "character %d  '%c'", s_char, s_char < 127 ? s_char : '?');
    ed_text(x, y, line, g_ed.accent);
    y = (s16)(y + ed_line() + 4);
    {
        int nw = cw, nh = ch;

        if (ed_number(x, y, "W", &nw, 1, 15, 1) | ed_number((s16)(x + 150), y, "H", &nh, 1, 16, 1)) {
            ed_font_resize(nw, nh);
            cells = ed_font(&cw, &ch);
        }
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Clear glyph")) {
        memset(cells + (size_t)c * cw * ch, 0, (size_t)cw * ch);
        ed_font_changed();
    }
    y = (s16)(y + ed_widget_height() + 8);
    glyphs(x, y, "The quick brown fox", 1, g_ed.white);
    glyphs(x, (s16)(y + ch + 4), "jumps over 12 dogs.", 1, g_ed.white);
    glyphs(x, (s16)(y + 2 * ch + 12), "Big", 3, g_ed.accent);
    y = (s16)(l.side.y2 - 3 * (ed_widget_height() + 4) - ed_line() - 4);
    ed_floor_buttons(x, y);
    ed_text(x, (s16)(l.side.y2 - ed_line()), ed_floor_status(), g_ed.accent);

    /* every character: click one */
    y = (s16)(ed_panel(&l.bottom, "Characters 32 to 255") + 2);
    cell_w = (s16)((l.bottom.x2 - l.bottom.x1 + 1) / cols);
    cell_h = (s16)((l.bottom.y2 - y + 1) / 7);
    zoom = (cell_h - 2) / ch < (cell_w - 2) / cw ? (cell_h - 2) / ch : (cell_w - 2) / cw;
    zoom = zoom < 1 ? 1 : zoom;
    for (c = 0; c < KIT_FONT_CHARS; c++) {
        s16 cx = (s16)(l.bottom.x1 + (c % cols) * cell_w), cy = (s16)(y + (c / cols) * cell_h);
        char one[2];

        one[0] = (char)(c + 32);
        one[1] = '\0';

        if (c + 32 == s_char) {
            ed_rect(cx, cy, (s16)(cx + cell_w - 1), (s16)(cy + cell_h - 1), g_ed.select);
        }
        glyphs((s16)(cx + 1), (s16)(cy + 1), one, zoom, c + 32 == s_char ? g_ed.accent : g_ed.white);
        if (ed_click(cx, cy, (s16)(cx + cell_w - 1), (s16)(cy + cell_h - 1))) {
            s_char = c + 32;
        }
    }
    ed_bars(tab, "click a character, then its pixels  W and H size every glyph");
}

void ed_project_font_key(int sc)
{
    int c = s_char;

    switch (sc) {
    case ED_KEY_LEFT: c--; break;
    case ED_KEY_RIGHT: c++; break;
    case ED_KEY_UP: c -= 32; break;
    case ED_KEY_DOWN: c += 32; break;
    default: break;
    }
    if (c >= 32 && c <= 255) {
        s_char = c;
    }
}
