/*
 * ed_script.c - the life viewer of a project: its scripts, life/NNN.life,
 * as text to change (life_text.c gives the form, docs/projects.md).
 *
 * The list on the left has the project's scripts and the objects that run
 * each one. The text of the selected one is on the right; every change is
 * assembled at once, and the first line that does not assemble is lit,
 * with the reason under the text. Choosing another script saves the one
 * left. Save writes the file; Build and play saves, builds the project
 * and reloads the floor with the scripts read again (ed_floor).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "platform.h"
#include "editor/ed_ui.h"
#include "editor/project.h"
#include "editor/writer.h"
#include "raster.h"
#include "world.h"

enum { MAX_SCRIPTS = 512 };

static int s_numbers[MAX_SCRIPTS];      /* the scripts the project has */
static int s_count;
static int s_row, s_first;
static int s_loaded = -1;               /* the script in the editor */
static int s_dirty;
static struct ed_textarea s_area;
static char s_check[200];
static int s_scanned;
static struct ed_linked s_linked;       /* the tracks beside the script */
static struct ed_textarea s_track;
static int s_track_shown = -1;
static struct world_object *s_objects;

static void path_of(char *out, size_t size, int n)
{
    snprintf(out, size, "%s/life/%03d.life", project_dir(), n);
}

/* Which life/NNN.life the project has. */
static void scan(void)
{
    char path[1200];
    int n;
    FILE *f;

    s_count = 0;
    for (n = 0; n < MAX_SCRIPTS; n++) {
        path_of(path, sizeof(path), n);
        if ((f = fopen(path, "rb")) != NULL) {
            fclose(f);
            s_numbers[s_count++] = n;
        }
    }
    s_scanned = 1;
}

static void check(void)
{
    struct wbuf b;
    char error[160];

    wb_init(&b);
    if (life_assemble(s_area.text, &b, error, sizeof(error))) {
        snprintf(s_check, sizeof(s_check), "Assembles: %u words", (unsigned)(b.size / 2));
        s_area.error_line = 0;
    } else {
        snprintf(s_check, sizeof(s_check), "%s", error);
        s_area.error_line = strncmp(error, "line ", 5) == 0 ? atoi(error + 5) : 0;
    }
    wb_free(&b);
}

static int save(void)
{
    char path[1200];
    FILE *f;
    size_t n;
    int ok;

    if (s_loaded < 0 || !s_dirty) {
        return 1;
    }
    path_of(path, sizeof(path), s_loaded);
    f = fopen(path, "wb");
    if (f == NULL) {
        snprintf(s_check, sizeof(s_check), "Cannot write life/%03d.life", s_loaded);
        return 0;
    }
    n = strlen(s_area.text);
    ok = fwrite(s_area.text, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    if (ok) {
        s_dirty = 0;
    }
    return ok;
}

static void load(int n)
{
    char path[1200];
    FILE *f;
    long size;
    char *text;

    save();
    path_of(path, sizeof(path), n);
    f = fopen(path, "rb");
    if (f == NULL) {
        return;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = malloc((size_t)size + 1);
    if (text != NULL && fread(text, 1, (size_t)size, f) == (size_t)size) {
        text[size] = '\0';
        ed_textarea_set(&s_area, text);
        s_loaded = n;
        s_dirty = 0;
        check();
    }
    free(text);
    fclose(f);
}

static void new_script(void)
{
    char path[1200];
    FILE *f;
    int n = s_count > 0 ? s_numbers[s_count - 1] + 1 : 0;

    if (n >= MAX_SCRIPTS) {
        return;
    }
    path_of(path, sizeof(path), n);
    f = fopen(path, "wb");
    if (f == NULL) {
        return;
    }
    fputs("; a new script\nEND\n", f);
    fclose(f);
    scan();
    s_row = s_count - 1;
    ed_list_follow(&s_row);
    load(n);
}

static void script_row(int index, char *out, size_t size)
{
    int count = 0, i, n = s_numbers[index], used = 0;
    const struct world_object *o = ed_objects(&count);
    char users[64] = "";

    for (i = 0; o != NULL && i < count && used < 4; i++) {
        if (o[i].life == n || o[i].field_24 == n) {
            size_t k = strlen(users);

            snprintf(users + k, sizeof(users) - k, " o%d", i);
            used++;
        }
    }
    snprintf(out, size, "%c%03d%s", n == s_loaded && s_dirty ? '*' : ' ', n, users);
}

static const struct world_object *object_at(int index)
{
    return &s_objects[index];
}

/* tracks/NNN.track into the pane */
static void show_track(int n)
{
    char path[1200];
    FILE *f;
    long size;
    char *text = NULL;

    s_track_shown = n;
    snprintf(path, sizeof(path), "%s/tracks/%03d.track", project_dir(), n);
    if ((f = fopen(path, "rb")) != NULL) {
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
        text = malloc((size_t)size + 1);
        if (text != NULL && fread(text, 1, (size_t)size, f) == (size_t)size) {
            text[size] = '\0';
        } else {
            free(text);
            text = NULL;
        }
        fclose(f);
    }
    ed_textarea_set(&s_track, text != NULL ? text : "; the project has no such track\n");
    free(text);
}

static void track_pane(const struct ed_box *box)
{
    int count = 0;

    s_objects = ed_objects(&count);
    ed_linked_find(&s_linked, s_loaded, s_area.text, s_objects != NULL ? object_at : NULL,
                   s_objects != NULL ? count : 0);
    if (s_linked.count > 0 && s_linked.tracks[s_linked.selected] != s_track_shown) {
        show_track(s_linked.tracks[s_linked.selected]);
    }
    if (ed_linked_draw(box, &s_linked, &s_track, 1) == 2) {
        save();
        ed_tracks_show(s_linked.tracks[s_linked.selected]);
    }
}

void ed_script_draw(int tab)
{
    struct ed_box list;
    s16 y, x, top = ed_top(), bottom = ed_bottom();

    ed_clear(g_ed.dim);
    if (!s_scanned) {
        scan();
        if (s_count > 0) {
            load(s_numbers[0]);
        }
    }
    list.x1 = 0;
    list.x2 = 159;
    list.y1 = top;
    list.y2 = bottom;
    y = ed_panel(&list, "Scripts, objects");
    if (ed_list(list.x1, y, list.x2, (s16)(bottom - 4 * (ed_widget_height() + 4) - 4), s_count,
                &s_row, &s_first, script_row) && s_row < s_count) {
        load(s_numbers[s_row]);
    }
    x = 4;
    y = (s16)(bottom - 4 * (ed_widget_height() + 4));
    if (ed_button(x, y, "New")) {
        new_script();
    }
    if (ed_button((s16)(x + 40), y, "Save")) {
        save();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Build and play")) {
        if (save()) {
            ed_floor_build_and_play();
        }
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Revert") && s_loaded >= 0) {
        s_dirty = 0;
        load(s_loaded);
    }
    raster_set_clip(list.x1, list.y1, list.x2, list.y2);
    ed_text(x, (s16)(y + ed_widget_height() + 4), ed_floor_status(), g_ed.accent);
    raster_reset_clip();

    {
        struct ed_box text, track;

        text.x1 = 161;
        text.y1 = top;
        text.x2 = 459;
        text.y2 = bottom;
        track.x1 = 461;
        track.y1 = top;
        track.x2 = (s16)(ed_width() - 1);
        track.y2 = bottom;

        s_area.highlight = ed_highlight_script;
        if (s_loaded >= 0) {
            track_pane(&track);
        }
        char title[64];

        snprintf(title, sizeof(title), s_loaded >= 0 ? "life/%03d.life%s" : "No script",
                 s_loaded, s_dirty ? " (changed)" : "");
        y = ed_panel(&text, title);
        if (s_loaded >= 0) {
            ed_textarea(text.x1, y, text.x2, (s16)(bottom - ed_line() - 4), &s_area);
            if (s_area.changed) {
                s_area.changed = 0;
                s_dirty = 1;
                check();
            }
            ed_text((s16)(text.x1 + 4), (s16)(bottom - ed_line()), s_check,
                    s_area.error_line > 0 || strncmp(s_check, "Assembles", 9) != 0 ? g_ed.accent
                                                                                   : g_ed.grey);
        }
    }
    ed_bars(tab, "click the text to type; Escape lets go of it  F10 back");
}

void ed_script_key(int sc)
{
    if (ed_list_key(sc, &s_row, s_count, 10) && s_row < s_count) {
        load(s_numbers[s_row]);
    }
}

void ed_script_close(void)
{
    save();
}
