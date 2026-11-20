/*
 * ed_linked.c - the track beside a life script: the life viewers
 * (ed_life.c for a shipped game, ed_script.c for a project) show, next to
 * the script, the tracks it goes with. Those are the tracks of the objects
 * that run the script (track mode 3 in objects.txt or the object table)
 * and the ones the script starts itself (MOVE 3 <track>).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "world.h"
#include "editor/ed_ui.h"

static void add(struct ed_linked *l, int track)
{
    int i;

    if (track < 0) {
        return;
    }
    for (i = 0; i < l->count; i++) {
        if (l->tracks[i] == track) {
            return;
        }
    }
    if (l->count < ED_LINKED_MAX) {
        /* in order */
        for (i = l->count; i > 0 && l->tracks[i - 1] > track; i--) {
            l->tracks[i] = l->tracks[i - 1];
        }
        l->tracks[i] = track;
        l->count++;
    }
}

void ed_linked_find(struct ed_linked *l, int script, const char *text,
                    const struct world_object *(*object)(int index), int objects)
{
    const char *p = text;
    int i, keep = l->count > 0 && l->selected < l->count ? l->tracks[l->selected] : -1;

    l->count = 0;
    for (i = 0; i < objects; i++) {
        const struct world_object *o = object(i);

        if (o != NULL && (o->life == script || o->field_24 == script) && o->track_mode == TRACK_SCRIPT) {
            add(l, o->track_number);
        }
    }
    /* MOVE 3 <track>, also oN.MOVE 3 <track> */
    while (p != NULL && *p != '\0') {
        const char *m = p;
        int mode, track;

        while (*m == ' ' || *m == '\t') {
            m++;
        }
        if (m[0] == 'o') {
            const char *dot = strchr(m, '.');
            const char *end = strchr(m, '\n');

            if (dot != NULL && (end == NULL || dot < end)) {
                m = dot + 1;
            }
        }
        if (strncmp(m, "MOVE ", 5) == 0 && sscanf(m + 5, "%d %d", &mode, &track) == 2
            && mode == TRACK_SCRIPT) {
            add(l, track);
        }
        p = strchr(p, '\n');
        p = p != NULL ? p + 1 : NULL;
    }
    l->selected = 0;
    for (i = 0; i < l->count; i++) {
        if (l->tracks[i] == keep) {
            l->selected = i;
        }
    }
}

int ed_linked_draw(const struct ed_box *box, struct ed_linked *l, struct ed_textarea *area,
                   int can_edit)
{
    char title[64];
    s16 y, x;
    int choice = 0;

    if (l->count == 0) {
        snprintf(title, sizeof(title), "Track");
    } else {
        snprintf(title, sizeof(title), "Track %03d  (%d of %d)", l->tracks[l->selected],
                 l->selected + 1, l->count);
    }
    y = ed_panel(box, title);
    x = (s16)(box->x1 + 4);
    if (l->count == 0) {
        ed_text(x, (s16)(y + 4), "No track: no object that", g_ed.grey);
        ed_text(x, (s16)(y + 4 + ed_line()), "runs it walks one, and it", g_ed.grey);
        ed_text(x, (s16)(y + 4 + 2 * ed_line()), "starts none (MOVE 3 n).", g_ed.grey);
        return 0;
    }
    if (ed_button(x, y, "<") && l->selected > 0) {
        l->selected--;
        choice = 1;
    }
    if (ed_button((s16)(x + 24), y, ">") && l->selected + 1 < l->count) {
        l->selected++;
        choice = 1;
    }
    if (can_edit && ed_button((s16)(x + 48), y, "Edit in Tracks")) {
        choice = 2;
    }
    y = (s16)(y + ed_widget_height() + 3);
    area->readonly = 1;
    area->highlight = ed_highlight_track;
    ed_textarea(box->x1, y, box->x2, box->y2, area);
    return choice;
}
