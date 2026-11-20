/*
 * ed_tracks.c - the tracks viewer: a project's tracks, tracks/NNN.track,
 * the paths that objects in track mode 3 walk (docs/projects.md).
 *
 * The list on the left has the tracks and the objects that walk each. The
 * text of the selected one is on the right (track_text.c gives the form),
 * assembled as it changes. Under it the floor the game is on shows the
 * track's points (GOTO, GOTO_Y, WARP) joined in their order: drag a point
 * to move it, which rewrites its line, or with Add on click the floor to
 * add a GOTO there before the track's END or REWIND.
 *
 * Saving a track makes the next Build and play start the game again, as
 * objects keep their place in their track.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "platform.h"
#include "raster.h"
#include "world.h"
#include "editor/ed_ui.h"
#include "editor/project.h"
#include "editor/writer.h"

enum { MAX_TRACKS = 512, MAX_POINTS = 128 };

static int s_numbers[MAX_TRACKS];
static int s_count, s_row, s_first, s_scanned;
static int s_loaded = -1, s_dirty;
static int s_show = -1;                 /* ed_tracks_show's */
static struct ed_textarea s_area;
static char s_check[200];

/* the points of the track, from its text */
static struct point {
    int line;                   /* from 0 */
    int room;
    s16 x, z;
} s_points[MAX_POINTS];
static int s_point_count, s_point = -1;
static int s_add;

static struct project_floor *s_floor;
static struct ed_box s_map;
static long s_cx, s_cz;
static int s_scale = 30, s_fitted = -1;
static int s_dragging;
static s16 s_drag_x, s_drag_y;

static void path_of(char *out, size_t size, int n)
{
    snprintf(out, size, "%s/tracks/%03d.track", project_dir(), n);
}

static void scan(void)
{
    char path[1200];
    FILE *f;
    int n;

    s_count = 0;
    for (n = 0; n < MAX_TRACKS; n++) {
        path_of(path, sizeof(path), n);
        if ((f = fopen(path, "rb")) != NULL) {
            fclose(f);
            s_numbers[s_count++] = n;
        }
    }
    s_scanned = 1;
}

/* The points: the lines that start with GOTO, GOTO_Y or WARP. */
static void parse_points(void)
{
    const char *p = s_area.text;
    int line = 0;

    s_point_count = 0;
    while (p != NULL && *p != '\0') {
        char name[16];
        int v[5], n = 0, k = 0;

        while (*p == ' ' || *p == '\t') {
            p++;
        }
        while ((isalnum((unsigned char)*p) || *p == '_') && k < 15) {
            name[k++] = *p++;
        }
        name[k] = '\0';
        while (n < 5) {
            char *end;
            long x = strtol(p, &end, 10);

            if (end == p) {
                break;
            }
            v[n++] = (int)x;
            p = end;
        }
        if (s_point_count < MAX_POINTS
            && ((strcmp(name, "GOTO") == 0 && n == 3) || (strcmp(name, "GOTO_Y") == 0 && n == 5)
                || (strcmp(name, "WARP") == 0 && n == 4))) {
            struct point *pt = &s_points[s_point_count++];

            pt->line = line;
            pt->room = v[0];
            pt->x = (s16)v[1];
            pt->z = (s16)(strcmp(name, "GOTO") == 0 ? v[2] : v[3]);
        }
        p = strchr(p, '\n');
        if (p != NULL) {
            p++;
        }
        line++;
    }
    if (s_point >= s_point_count) {
        s_point = s_point_count - 1;
    }
}

static void check(void)
{
    struct wbuf b;
    char error[160];

    wb_init(&b);
    if (track_assemble(s_area.text, &b, error, sizeof(error))) {
        snprintf(s_check, sizeof(s_check), "Assembles: %u words", (unsigned)(b.size / 2));
        s_area.error_line = 0;
    } else {
        snprintf(s_check, sizeof(s_check), "%s", error);
        s_area.error_line = strncmp(error, "line ", 5) == 0 ? atoi(error + 5) : 0;
    }
    wb_free(&b);
    parse_points();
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
    if ((f = fopen(path, "wb")) == NULL) {
        snprintf(s_check, sizeof(s_check), "Cannot write tracks/%03d.track", s_loaded);
        return 0;
    }
    n = strlen(s_area.text);
    ok = fwrite(s_area.text, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    if (ok) {
        s_dirty = 0;
        ed_floor_restart_next();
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
    if ((f = fopen(path, "rb")) == NULL) {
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
        s_point = -1;
        check();
    }
    free(text);
    fclose(f);
}

static void new_track(void)
{
    char path[1200], dir[1200];
    FILE *f;
    int n = s_count > 0 ? s_numbers[s_count - 1] + 1 : 0;

    if (n >= MAX_TRACKS) {
        return;
    }
    snprintf(dir, sizeof(dir), "%s/tracks", project_dir());
    platform_make_dir(dir);
    path_of(path, sizeof(path), n);
    if ((f = fopen(path, "wb")) == NULL) {
        return;
    }
    fputs("; GOTO <room> <x> <z> for each point; REWIND walks it again\nREWIND\n", f);
    fclose(f);
    scan();
    s_row = s_count - 1;
    ed_list_follow(&s_row);
    load(n);
}

/* ---- changing lines -------------------------------------------------------- */

/* Replaces line `line` (from 0) with `text`, or inserts it before that
 * line when `insert`, or deletes the line when text is NULL. */
static void edit_line(int line, const char *text, int insert)
{
    const char *s = s_area.text, *start = s, *end;
    struct wbuf b;
    int i;

    for (i = 0; i < line && start != NULL; i++) {
        start = strchr(start, '\n');
        start = start != NULL ? start + 1 : NULL;
    }
    if (start == NULL) {
        start = s + strlen(s);
    }
    end = strchr(start, '\n');
    end = end != NULL ? end + 1 : start + strlen(start);
    wb_init(&b);
    wb_bytes(&b, s, (size_t)(start - s));
    if (text != NULL) {
        wb_bytes(&b, text, strlen(text));
        wb_bytes(&b, "\n", 1);
    }
    if (insert) {
        wb_bytes(&b, start, strlen(start));
    } else {
        wb_bytes(&b, end, strlen(end));
    }
    wb_u8(&b, 0);
    if (!b.failed) {
        size_t cursor = s_area.cursor;
        int first = s_area.first;

        ed_textarea_set(&s_area, (const char *)b.data);
        s_area.cursor = cursor < strlen(s_area.text) ? cursor : strlen(s_area.text);
        s_area.first = first;
        s_dirty = 1;
        check();
    }
    wb_free(&b);
}

/* The point's line written again with its new x and z. */
static void move_point(int k)
{
    const struct point *pt = &s_points[k];
    const char *start = s_area.text;
    char name[16], line[128];
    int v[5], n = 0, i, j = 0;

    for (i = 0; i < pt->line; i++) {
        start = strchr(start, '\n') + 1;
    }
    while (*start == ' ' || *start == '\t') {
        start++;
    }
    while ((isalnum((unsigned char)*start) || *start == '_') && j < 15) {
        name[j++] = *start++;
    }
    name[j] = '\0';
    while (n < 5) {
        char *end;
        long x = strtol(start, &end, 10);

        if (end == start) {
            break;
        }
        v[n++] = (int)x;
        start = end;
    }
    v[1] = pt->x;
    if (strcmp(name, "GOTO") == 0) {
        v[2] = pt->z;
    } else {
        v[3] = pt->z;
    }
    j = snprintf(line, sizeof(line), "%s", name);
    for (i = 0; i < n; i++) {
        j += snprintf(line + j, sizeof(line) - (size_t)j, " %d", v[i]);
    }
    edit_line(pt->line, line, 0);
}

/* A GOTO at the end of the track, before its last END or REWIND. */
static void add_point(int room, s16 x, s16 z)
{
    const char *p = s_area.text;
    char line[64];
    int at = -1, n = 0;

    while (p != NULL && *p != '\0') {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (strncmp(p, "END", 3) == 0 || strncmp(p, "REWIND", 6) == 0) {
            at = n;
        }
        p = strchr(p, '\n');
        p = p != NULL ? p + 1 : NULL;
        n++;
    }
    snprintf(line, sizeof(line), "GOTO %d %d %d", room, x, z);
    edit_line(at >= 0 ? at : n, line, 1);
    s_point = s_point_count - 1;
}

/* ---- the floor ------------------------------------------------------------- */

static s16 mx(long x)
{
    long v = (s_map.x1 + s_map.x2) / 2 + (x - s_cx) / s_scale;

    return (s16)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
}

static s16 my(long z)
{
    long v = (s_map.y1 + s_map.y2) / 2 - (z - s_cz) / s_scale;

    return (s16)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
}

static long ox(int r)
{
    return r >= 0 && r < s_floor->room_count ? (long)s_floor->rooms[r].x * 10 : 0;
}

static long oz(int r)
{
    return r >= 0 && r < s_floor->room_count ? -(long)s_floor->rooms[r].z * 10 : 0;
}

static void fit(void)
{
    long x1 = 1L << 30, x2 = -(1L << 30), z1 = 1L << 30, z2 = -(1L << 30), w, h;
    int r;

    for (r = 0; r < s_floor->room_count; r++) {
        s16 b[4];

        project_room_bounds(&s_floor->rooms[r], b);
        x1 = b[0] + ox(r) < x1 ? b[0] + ox(r) : x1;
        x2 = b[1] + ox(r) > x2 ? b[1] + ox(r) : x2;
        z1 = b[2] + oz(r) < z1 ? b[2] + oz(r) : z1;
        z2 = b[3] + oz(r) > z2 ? b[3] + oz(r) : z2;
    }
    if (x1 > x2) {
        x1 = z1 = -3000;
        x2 = z2 = 3000;
    }
    s_cx = (x1 + x2) / 2;
    s_cz = (z1 + z2) / 2;
    w = (x2 - x1) / (s_map.x2 - s_map.x1 - 24) + 1;
    h = (z2 - z1) / (s_map.y2 - s_map.y1 - 24) + 1;
    s_scale = (int)(w > h ? w : h);
}

/* The room of the floor whose bounds hold a floor point, else the game's. */
static int room_at(long x, long z)
{
    int r;

    for (r = 0; r < s_floor->room_count; r++) {
        s16 b[4];

        project_room_bounds(&s_floor->rooms[r], b);
        if (x >= b[0] + ox(r) && x <= b[1] + ox(r) && z >= b[2] + oz(r) && z <= b[3] + oz(r)) {
            return r;
        }
    }
    return g_cur_room;
}

static void map_draw(void)
{
    int r, i, picked = -1;
    long picked_d = 37;
    s16 lx = 0, ly = 0;

    ed_rect(s_map.x1, s_map.y1, s_map.x2, s_map.y2, g_ed.black);
    raster_set_clip(s_map.x1, s_map.y1, s_map.x2, s_map.y2);
    for (r = 0; r < s_floor->room_count; r++) {
        const struct wr_room *room = &s_floor->rooms[r];

        for (i = 0; i < room->hardcol_count; i++) {
            const s16 *z = room->hardcol[i].zv;
            s16 a = mx(z[0] + ox(r)), b = mx(z[1] + ox(r)), c = my(z[4] + oz(r)), d = my(z[5] + oz(r));

            raster_line(a, c, b, c, g_ed.grey);
            raster_line(b, c, b, d, g_ed.grey);
            raster_line(b, d, a, d, g_ed.grey);
            raster_line(a, d, a, c, g_ed.grey);
        }
    }
    for (i = 0; i < s_point_count; i++) {
        const struct point *pt = &s_points[i];
        s16 px = mx(pt->x + ox(pt->room)), py = my(pt->z + oz(pt->room));
        long dx = px - g_ed_mouse.x, dy = py - g_ed_mouse.y;
        char label[8];

        if (i > 0) {
            raster_line(lx, ly, px, py, g_ed.select);
        }
        ed_rect((s16)(px - 2), (s16)(py - 2), (s16)(px + 2), (s16)(py + 2),
                i == s_point ? g_ed.accent : g_ed.white);
        snprintf(label, sizeof(label), "%d", i);
        ed_text((s16)(px + 4), (s16)(py - 4), label, i == s_point ? g_ed.accent : g_ed.grey);
        if (dx * dx + dy * dy < picked_d) {
            picked_d = dx * dx + dy * dy;
            picked = i;
        }
        lx = px;
        ly = py;
    }
    raster_reset_clip();

    if (ed_click(s_map.x1, s_map.y1, s_map.x2, s_map.y2)) {
        long wx = s_cx + (long)(g_ed_mouse.x - (s_map.x1 + s_map.x2) / 2) * s_scale;
        long wz = s_cz - (long)(g_ed_mouse.y - (s_map.y1 + s_map.y2) / 2) * s_scale;

        if (picked >= 0) {
            s_point = picked;
            s_dragging = 1;
            s_drag_x = g_ed_mouse.x;
            s_drag_y = g_ed_mouse.y;
        } else if (s_add && s_loaded >= 0) {
            int room = room_at(wx, wz);

            add_point(room, (s16)((wx - ox(room)) / 50 * 50), (s16)((wz - oz(room)) / 50 * 50));
        }
    }
    if (!g_ed_mouse.held) {
        s_dragging = 0;
    }
    if (s_dragging && s_point >= 0 && s_point < s_point_count) {
        int dx = (g_ed_mouse.x - s_drag_x) * s_scale / 50 * 50;
        int dz = -(g_ed_mouse.y - s_drag_y) * s_scale / 50 * 50;

        if (dx != 0 || dz != 0) {
            s_points[s_point].x = (s16)(s_points[s_point].x + dx);
            s_points[s_point].z = (s16)(s_points[s_point].z + dz);
            s_drag_x = (s16)(s_drag_x + dx / s_scale);
            s_drag_y = (s16)(s_drag_y - dz / s_scale);
            move_point(s_point);
        }
    }
}

/* ---- the viewer ------------------------------------------------------------ */

static void track_row(int index, char *out, size_t size)
{
    int count = 0, i, n = s_numbers[index], used = 0;
    const struct world_object *o = ed_objects(&count);
    char users[64] = "";

    for (i = 0; o != NULL && i < count && used < 4; i++) {
        if (o[i].track_mode == 3 && o[i].track_number == n) {
            size_t k = strlen(users);

            snprintf(users + k, sizeof(users) - k, " o%d", i);
            used++;
        }
    }
    snprintf(out, size, "%c%03d%s", n == s_loaded && s_dirty ? '*' : ' ', n, users);
}

static void tracks_draw(void)
{
    struct ed_box list, text;
    s16 y, x, top = ed_top(), bottom = ed_bottom(), split = (s16)(ed_top() + 200);

    ed_clear(g_ed.dim);
    s_floor = ed_floor();
    if (s_floor == NULL) {
        ed_text(8, (s16)(top + 8), game_is_project() ? ed_floor_status()
                : "The tracks of a game made with the engine can be changed here;", g_ed.white);
        if (!game_is_project()) {
            ed_text(8, (s16)(top + 8 + ed_line()), "this is not one (docs/projects.md).", g_ed.white);
        }
        ed_bars(11, "Tab next  F10 back");
        return;
    }
    if (!s_scanned) {
        scan();
        if (s_count > 0 && s_show < 0) {
            load(s_numbers[0]);
        }
    }
    if (s_show >= 0) {
        int i;

        for (i = 0; i < s_count; i++) {
            if (s_numbers[i] == s_show) {
                s_row = i;
                ed_list_follow(&s_row);
                load(s_show);
            }
        }
        s_show = -1;
    }
    s_area.highlight = ed_highlight_track;
    list.x1 = 0;
    list.x2 = 159;
    list.y1 = top;
    list.y2 = bottom;
    y = ed_panel(&list, "Tracks, objects");
    if (ed_list(list.x1, y, list.x2, (s16)(bottom - 5 * (ed_widget_height() + 4) - 4), s_count,
                &s_row, &s_first, track_row) && s_row < s_count) {
        load(s_numbers[s_row]);
    }
    x = 4;
    y = (s16)(bottom - 5 * (ed_widget_height() + 4));
    if (ed_button(x, y, "New")) {
        new_track();
    }
    if (ed_button((s16)(x + 40), y, "Save")) {
        save();
    }
    y = (s16)(y + ed_widget_height() + 4);
    ed_check(x, y, "Add", &s_add);
    if (ed_button((s16)(x + 48), y, "Delete point") && s_point >= 0 && s_point < s_point_count) {
        edit_line(s_points[s_point].line, NULL, 0);
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Build and play") && save()) {
        ed_floor_build_and_play();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Revert") && s_loaded >= 0) {
        s_dirty = 0;
        load(s_loaded);
    }
    raster_set_clip(list.x1, list.y1, list.x2, list.y2);
    ed_text(x, (s16)(y + ed_widget_height() + 4), ed_floor_status(), g_ed.accent);
    raster_reset_clip();

    text.x1 = 161;
    text.x2 = (s16)(ed_width() - 1);
    text.y1 = top;
    text.y2 = split;
    {
        char title[64];

        snprintf(title, sizeof(title), s_loaded >= 0 ? "tracks/%03d.track%s" : "No track",
                 s_loaded, s_dirty ? " (changed)" : "");
        y = ed_panel(&text, title);
    }
    if (s_loaded >= 0) {
        ed_textarea(text.x1, y, text.x2, (s16)(split - ed_line() - 2), &s_area);
        if (s_area.changed) {
            s_area.changed = 0;
            s_dirty = 1;
            check();
        }
        ed_text((s16)(text.x1 + 4), (s16)(split - ed_line()), s_check,
                s_area.error_line > 0 || strncmp(s_check, "Assembles", 9) != 0 ? g_ed.accent
                                                                               : g_ed.grey);
    }
    s_map.x1 = 161;
    s_map.x2 = (s16)(ed_width() - 1);
    s_map.y1 = (s16)(split + 2);
    s_map.y2 = bottom;
    if (s_fitted != ed_floor_generation()) {
        s_fitted = ed_floor_generation();
        fit();
    }
    map_draw();
    ed_bars(11, "drag a point; with Add, click the floor  Escape lets go of the text");
}

void ed_tracks_show(int n)
{
    s_show = n;
    s_scanned = 0;          /* the script viewer may have made it */
    ed_show(&ed_view_tracks);
}

static void tracks_key(int sc)
{
    if (ed_list_key(sc, &s_row, s_count, 10) && s_row < s_count) {
        load(s_numbers[s_row]);
    }
}

static void tracks_close(void)
{
    save();
}

const struct ed_viewer ed_view_tracks = {
    "Tracks", NULL, tracks_close, tracks_key, tracks_draw
};
