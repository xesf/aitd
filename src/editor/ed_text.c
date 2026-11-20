/*
 * ed_text.c - the text viewer: the language's text table as the game
 * loaded it (messages, object names, dialogue lines, menu words), a row
 * per record, and the selected record in full, wrapped, underneath. The
 * Find field keeps the records whose text or id holds what it says, case
 * ignored.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "text.h"
#include "editor/ed_ui.h"

static int s_selected;          /* a row of the filtered list */
static int s_first;
static char s_find[64];
static char s_filtered[sizeof(s_find)];    /* what the rows were kept for */
static int *s_rows;             /* the records the filter keeps */
static int s_row_count;

/* Whether `text` holds `part`, case ignored. */
static int holds(const char *text, const char *part)
{
    size_t n = strlen(part), i;

    for (; *text != '\0'; text++) {
        for (i = 0; i < n && text[i] != '\0'
                    && tolower((unsigned char)text[i]) == tolower((unsigned char)part[i]); i++) {
        }
        if (i == n) {
            return 1;
        }
    }
    return n == 0;
}

static void filter(void)
{
    int count = text_record_count(), i;

    free(s_rows);
    s_rows = malloc(sizeof(*s_rows) * (size_t)(count > 0 ? count : 1));
    s_row_count = 0;
    memcpy(s_filtered, s_find, sizeof(s_filtered));
    for (i = 0; i < count && s_rows != NULL; i++) {
        const struct text_record *r = text_record_at(i);
        char id[16];

        if (r == NULL) {
            continue;
        }
        snprintf(id, sizeof(id), "%d", r->id);
        if (holds(r->text != NULL ? r->text : "", s_find) || strcmp(id, s_find) == 0) {
            s_rows[s_row_count++] = i;
        }
    }
}

static void text_open(void)
{
    filter();
}

static void text_close(void)
{
    free(s_rows);
    s_rows = NULL;
    s_row_count = 0;
}

static void row(int index, char *out, size_t size)
{
    const struct text_record *r = text_record_at(s_rows[index]);

    snprintf(out, size, "%4d  %s", r != NULL ? r->id : 0, r != NULL && r->text != NULL ? r->text : "");
}

static void text_key(int sc)
{
    ed_list_key(sc, &s_selected, s_row_count, 10);
}

/* Breaks the text at spaces to fit the width, a line at a time. */
static void wrapped(s16 x, s16 y, s16 width, s16 bottom, const char *text)
{
    char line[256];
    size_t used = 0;

    line[0] = '\0';
    while (*text != '\0' && y + ed_line_game() <= bottom) {
        const char *end = text;
        char word[128];
        size_t n;

        while (*end != '\0' && *end != ' ') {
            end++;
        }
        n = (size_t)(end - text);
        if (n >= sizeof(word)) {
            n = sizeof(word) - 1;
        }
        memcpy(word, text, n);
        word[n] = '\0';
        if (used > 0) {
            char test[256 + 128];

            snprintf(test, sizeof(test), "%s %s", line, word);
            if (ed_text_game_width(test) > width) {
                ed_text_game(x, y, line, g_ed.white);
                y = (s16)(y + ed_line_game());
                line[0] = '\0';
                used = 0;
            }
        }
        if (used > 0 && used + 1 < sizeof(line)) {
            line[used++] = ' ';
            line[used] = '\0';
        }
        strncat(line, word, sizeof(line) - used - 1);
        used = strlen(line);
        text = *end == ' ' ? end + 1 : end;
    }
    if (used > 0 && y + ed_line_game() <= bottom) {
        ed_text_game(x, y, line, g_ed.white);
    }
}

static void text_draw(void)
{
    struct ed_layout l;
    const struct text_record *r = NULL;
    char line[96];
    s16 y, x;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    y = ed_panel(&l.top, "Text table");
    ed_list(l.top.x1, y, l.top.x2, l.top.y2, s_row_count, &s_selected, &s_first, row);

    y = (s16)(ed_panel(&l.bottom, "Record") + 3);
    x = (s16)(l.bottom.x1 + 4);
    ed_text(x, (s16)(y + 2), "Find", g_ed.grey);
    ed_field((s16)(x + 40), y, 200, s_find, sizeof(s_find));
    if (strcmp(s_filtered, s_find) != 0) {
        filter();
        s_selected = 0;
        s_first = 0;
    }
    if (s_selected >= s_row_count) {
        s_selected = s_row_count > 0 ? s_row_count - 1 : 0;
    }
    if (s_row_count > 0) {
        r = text_record_at(s_rows[s_selected]);
    }
    snprintf(line, sizeof(line), "%d of %d records", s_row_count, text_record_count());
    ed_text((s16)(x + 252), (s16)(y + 2), line, g_ed.grey);
    y = (s16)(y + ed_widget_height() + 4);
    if (r != NULL) {
        snprintf(line, sizeof(line), "record %d  id %d  width %d", s_rows[s_selected], r->id,
                 r->width);
        ed_text(x, y, line, g_ed.accent);
        if (r->text != NULL) {
            wrapped(x, (s16)(y + ed_line() + 2), (s16)(l.bottom.x2 - x - 4), l.bottom.y2, r->text);
        }
    }
    ed_bars(3, "Up/Dn PgUp/PgDn record  click Find to search  Tab next");
}

const struct ed_viewer ed_view_texts = {
    "Texts", text_open, text_close, text_key, text_draw
};
