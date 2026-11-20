/*
 * ed_cameras.c - the cameras viewer: a project's cameras, to place, aim
 * and give rooms to (docs/projects.md).
 *
 * The view shows the background the selected camera will get, drawn from
 * the boxes of the rooms it shows (project_preview), as it changes. The
 * side panel has the camera's values, Aim, which turns it to the middle
 * of its first room, the rooms it shows, and for one of those rooms the
 * zone where the player has to be for this camera to show it (else the
 * whole room).
 *
 * The bottom shows the floor from above: the rooms' boxes, the cameras,
 * the floor the selected camera sees (dots) and its zones. Click a camera
 * to select it and drag it to move it. The floor is ed_floor's, shared
 * with the rooms viewer, and saved and built with the same buttons.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "exe_tables.h"
#include "game.h"
#include "r3d.h"
#include "raster.h"
#include "world.h"
#include "editor/ed_ui.h"
#include "editor/kit.h"
#include "editor/project.h"

static struct project_floor *s_floor;
static int s_generation = -1;
static int s_camera, s_camera_first;
static int s_view_room;         /* the room whose zone the side panel shows */
static u8 s_preview[64000];
static u8 s_palette[AITD_PALETTE_BYTES];   /* the preview's, 8 bit as on screen */
static int s_own;               /* the preview is the project's picture: 1, -1 unreadable */
static char s_picture_status[160];
static int s_wires = 1;
static s16 s_preview_key[9 + 2 * PROJECT_ROOMS + 1];
static int s_preview_changes = -1;
static int s_changes;           /* counts the changes made here */

/* the map */
static struct ed_box s_map;
static long s_cx, s_cz;
static int s_scale = 30;
static int s_dragging;
static s16 s_drag_x, s_drag_y;

static void changed(void)
{
    ed_floor_changed();
    s_changes++;
}

static int camera_valid(void)
{
    return s_floor != NULL && s_camera >= 0 && s_camera < s_floor->camera_count;
}

/* ---- the preview ---------------------------------------------------------- */

static void preview(const struct ed_box *box)
{
    s16 key[9 + 2 * PROJECT_ROOMS + 1];
    int v;

    memset(key, 0, sizeof(key));
    if (camera_valid()) {
        memcpy(key, s_floor->cameras[s_camera].head, sizeof(s16) * 9);
        for (v = 0; v < s_floor->cameras[s_camera].view_count; v++) {
            key[9 + v] = (s16)s_floor->cameras[s_camera].views[v];
        }
        key[9 + 2 * PROJECT_ROOMS] = (s16)s_camera;
    }
    /* drawn again when the camera or the rooms change */
    if (memcmp(key, s_preview_key, sizeof(key)) != 0 || s_preview_changes != s_changes) {
        memcpy(s_preview_key, key, sizeof(key));
        s_preview_changes = s_changes;
        if (camera_valid()) {
            u8 pal6[AITD_PALETTE_BYTES];
            const u8 *overlay = game_current()->palette_overlay;
            int i;

            s_own = project_preview(project_dir(), g_cur_floor, s_floor, s_camera, s_preview, pal6, 0);
            snprintf(s_picture_status, sizeof(s_picture_status), "%s",
                     s_own > 0 ? "Picture: backgrounds/ of the project"
                     : s_own < 0 ? project_error() : "Drawn from the boxes");
            /* as world.c sets a 6 bit camera palette on screen */
            if (overlay != NULL) {
                memcpy(pal6, overlay, 48);
            }
            for (i = 0; i < AITD_PALETTE_BYTES; i++) {
                s_palette[i] = (u8)(pal6[i] * 255u / 63u);
            }
        } else {
            memset(s_preview, 0, sizeof(s_preview));
        }
    }
    ed_use_palette(s_palette);
    ed_blit_scaled(box, s_preview, 320, 200);
}

/* The boxes of the rooms the camera shows, as wires over the preview, to
 * line a picture up with them. */
static void wires(const struct ed_box *box)
{
    static const u8 edges[12][2] = {
        { 0, 1 }, { 1, 3 }, { 3, 2 }, { 2, 0 }, { 4, 5 }, { 5, 7 },
        { 7, 6 }, { 6, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }
    };
    const s16 *h = s_floor->cameras[s_camera].head;
    const struct wr_room *base;
    int v, i, k;

    if (s_floor->cameras[s_camera].view_count == 0) {
        return;
    }
    base = &s_floor->rooms[s_floor->cameras[s_camera].views[0]];
    r3d_set_camera_angles(h[0], h[1], h[2]);
    r3d_set_camera_position((s16)((h[3] - base->x) * 10), (s16)((base->y - h[4]) * 10),
                            (s16)((base->z - h[5]) * 10));
    r3d_set_projection(160, 100, h[6], h[7], h[8]);
    raster_set_clip(box->x1, box->y1, box->x2, box->y2);
    for (v = 0; v < s_floor->cameras[s_camera].view_count; v++) {
        const struct wr_room *r = &s_floor->rooms[s_floor->cameras[s_camera].views[v]];
        long dx = (long)(base->x - r->x) * 10, dy = (long)(base->y - r->y) * 10;
        long dz = (long)(base->z - r->z) * 10;

        for (i = 0; i < r->hardcol_count; i++) {
            const s16 *z = r->hardcol[i].zv;
            s16 sx[8], sy[8];
            int ok[8];

            for (k = 0; k < 8; k++) {
                r3d_world_to_camera((s16)(z[k & 1] - dx), (s16)(z[2 + ((k >> 1) & 1)] + dy),
                                    (s16)(z[4 + ((k >> 2) & 1)] + dz));
                ok[k] = g_r3d_z + h[6] > 50;
                if (ok[k]) {
                    long x, y;

                    r3d_project(g_r3d_x, g_r3d_y, g_r3d_z);
                    x = box->x1 + (long)g_r3d_screen_x * (box->x2 - box->x1 + 1) / 320;
                    y = box->y1 + (long)g_r3d_screen_y * (box->y2 - box->y1 + 1) / 200;
                    sx[k] = (s16)(x < -2000 ? -2000 : x > 2000 ? 2000 : x);
                    sy[k] = (s16)(y < -2000 ? -2000 : y > 2000 ? 2000 : y);
                }
            }
            for (k = 0; k < 12; k++) {
                int a = edges[k][0], b = edges[k][1];

                if (ok[a] && ok[b]) {
                    raster_line(sx[a], sy[a], sx[b], sy[b], g_ed.accent);
                }
            }
        }
    }
    raster_reset_clip();
}

/* ---- the map ------------------------------------------------------------- */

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

static long room_ox(int r)
{
    return (long)s_floor->rooms[r].x * 10;
}

static long room_oz(int r)
{
    return -(long)s_floor->rooms[r].z * 10;
}

static void map_rect(long x1, long z1, long x2, long z2, u8 colour)
{
    s16 a = mx(x1), b = mx(x2), c = my(z1), d = my(z2);

    raster_line(a, c, b, c, colour);
    raster_line(b, c, b, d, colour);
    raster_line(b, d, a, d, colour);
    raster_line(a, d, a, c, colour);
}

static void map_fit(void)
{
    long x1 = 1L << 30, x2 = -(1L << 30), z1 = 1L << 30, z2 = -(1L << 30), w, h;
    int r, c;

    for (r = 0; r < s_floor->room_count; r++) {
        s16 b[4];

        project_room_bounds(&s_floor->rooms[r], b);
        x1 = b[0] + room_ox(r) < x1 ? b[0] + room_ox(r) : x1;
        x2 = b[1] + room_ox(r) > x2 ? b[1] + room_ox(r) : x2;
        z1 = b[2] + room_oz(r) < z1 ? b[2] + room_oz(r) : z1;
        z2 = b[3] + room_oz(r) > z2 ? b[3] + room_oz(r) : z2;
    }
    for (c = 0; c < s_floor->camera_count; c++) {
        long x = (long)s_floor->cameras[c].head[3] * 10, z = -(long)s_floor->cameras[c].head[5] * 10;

        x1 = x < x1 ? x : x1;
        x2 = x > x2 ? x : x2;
        z1 = z < z1 ? z : z1;
        z2 = z > z2 ? z : z2;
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

/* Dots on the floor of the camera's first room where the camera sees the
 * floor: headings all round, distances out to 9000 units. */
static void coverage(int c)
{
    const s16 *h = s_floor->cameras[c].head;
    int base, a, d;
    long ex, ey, ez;

    if (s_floor->cameras[c].view_count == 0) {
        return;
    }
    base = s_floor->cameras[c].views[0];
    ex = (long)(h[3] - s_floor->rooms[base].x) * 10;
    ey = (long)(s_floor->rooms[base].y - h[4]) * 10;
    ez = (long)(s_floor->rooms[base].z - h[5]) * 10;
    r3d_set_camera_angles(h[0], h[1], h[2]);
    r3d_set_camera_position((s16)ex, (s16)ey, (s16)ez);
    r3d_set_projection(160, 100, h[6], h[7], h[8]);
    for (a = 0; a < 1024; a += 8) {
        for (d = 250; d <= 9000; d += 250) {
            long x = ex + (long)g_sin_table[a & 0x3ff] * d / 16384;
            long z = ez + (long)g_sin_table[(a + 256) & 0x3ff] * d / 16384;

            if (x < -32000 || x > 32000 || z < -32000 || z > 32000) {
                continue;
            }
            r3d_world_to_camera((s16)x, 0, (s16)z);
            if (g_r3d_z + h[6] <= 50) {
                continue;
            }
            r3d_project(g_r3d_x, g_r3d_y, g_r3d_z);
            if (g_r3d_screen_x >= 0 && g_r3d_screen_x < 320 && g_r3d_screen_y >= 0
                && g_r3d_screen_y < 200) {
                s16 px = mx(x + room_ox(base)), py = my(z + room_oz(base));

                raster_point(px, py, g_ed.select);
            }
        }
    }
}

static void map_draw(void)
{
    int r, c, i, v, picked = -1;
    long picked_d = 50;

    ed_rect(s_map.x1, s_map.y1, s_map.x2, s_map.y2, g_ed.black);
    raster_set_clip(s_map.x1, s_map.y1, s_map.x2, s_map.y2);
    if (camera_valid()) {
        coverage(s_camera);
    }
    for (r = 0; r < s_floor->room_count; r++) {
        const struct wr_room *room = &s_floor->rooms[r];

        for (i = 0; i < room->hardcol_count; i++) {
            const s16 *z = room->hardcol[i].zv;

            map_rect(z[0] + room_ox(r), z[4] + room_oz(r), z[1] + room_ox(r), z[5] + room_oz(r),
                     g_ed.grey);
        }
    }
    if (camera_valid()) {
        for (v = 0; v < s_floor->cameras[s_camera].view_count; v++) {
            int room = s_floor->cameras[s_camera].views[v];
            const s16 *z = s_floor->cameras[s_camera].zone[v];

            if (s_floor->cameras[s_camera].has_zone[v]) {
                map_rect(z[0] + room_ox(room), z[1] + room_oz(room), z[2] + room_ox(room),
                         z[3] + room_oz(room), g_ed.select);
            }
        }
    }
    for (c = 0; c < s_floor->camera_count; c++) {
        long x = (long)s_floor->cameras[c].head[3] * 10, z = -(long)s_floor->cameras[c].head[5] * 10;
        s16 px = mx(x), py = my(z);
        u8 colour = c == s_camera ? g_ed.accent : g_ed.white;
        long dx = px - g_ed_mouse.x, dy = py - g_ed_mouse.y;
        char label[8];

        ed_rect((s16)(px - 2), (s16)(py - 2), (s16)(px + 2), (s16)(py + 2), colour);
        snprintf(label, sizeof(label), "%d", c);
        ed_text((s16)(px + 4), (s16)(py - 4), label, colour);
        if (dx * dx + dy * dy < picked_d) {
            picked_d = dx * dx + dy * dy;
            picked = c;
        }
    }
    raster_reset_clip();

    if (ed_click(s_map.x1, s_map.y1, s_map.x2, s_map.y2) && picked >= 0) {
        s_camera = picked;
        ed_list_follow(&s_camera);
        s_dragging = 1;
        s_drag_x = g_ed_mouse.x;
        s_drag_y = g_ed_mouse.y;
    }
    if (!g_ed_mouse.held) {
        s_dragging = 0;
    }
    if (s_dragging && camera_valid()) {
        /* in tenths, whole steps of 10 */
        int dx = (g_ed_mouse.x - s_drag_x) * s_scale / 100 * 10;
        int dz = (g_ed_mouse.y - s_drag_y) * s_scale / 100 * 10;
        s16 *h = s_floor->cameras[s_camera].head;

        if (dx != 0 || dz != 0) {
            h[3] = (s16)(h[3] + dx);
            h[5] = (s16)(h[5] + dz);
            s_drag_x = (s16)(s_drag_x + dx * 10 / s_scale);
            s_drag_y = (s16)(s_drag_y + dz * 10 / s_scale);
            changed();
        }
    }
    {
        int w = ed_wheel(s_map.x1, s_map.y1, s_map.x2, s_map.y2);

        while (w > 0 && s_scale > 2) {
            s_scale = s_scale * 4 / 5;
            w--;
        }
        while (w < 0 && s_scale < 400) {
            s_scale = s_scale * 5 / 4 + 1;
            w++;
        }
    }
}

/* ---- the side panel ------------------------------------------------------ */

static int shows(int c, int room)
{
    int v;

    for (v = 0; v < s_floor->cameras[c].view_count; v++) {
        if (s_floor->cameras[c].views[v] == room) {
            return v;
        }
    }
    return -1;
}

static void set_shows(int c, int room, int on)
{
    int v = shows(c, room), n = s_floor->cameras[c].view_count;

    if (on && v < 0 && n < PROJECT_ROOMS) {
        s_floor->cameras[c].views[n] = room;
        s_floor->cameras[c].has_zone[n] = 0;
        s_floor->cameras[c].view_count = n + 1;
    } else if (!on && v >= 0) {
        memmove(&s_floor->cameras[c].views[v], &s_floor->cameras[c].views[v + 1],
                sizeof(int) * (size_t)(n - v - 1));
        memmove(&s_floor->cameras[c].zone[v], &s_floor->cameras[c].zone[v + 1],
                sizeof(s_floor->cameras[c].zone[0]) * (size_t)(n - v - 1));
        memmove(&s_floor->cameras[c].has_zone[v], &s_floor->cameras[c].has_zone[v + 1],
                sizeof(int) * (size_t)(n - v - 1));
        s_floor->cameras[c].view_count = n - 1;
    }
    changed();
}

/* Turns the camera to the middle of its first room, at chest height. */
static void aim(void)
{
    s16 *h = s_floor->cameras[s_camera].head, b[4], alpha = h[0], beta = h[1];
    const struct wr_room *r;

    if (s_floor->cameras[s_camera].view_count == 0) {
        return;
    }
    r = &s_floor->rooms[s_floor->cameras[s_camera].views[0]];
    project_room_bounds(r, b);
    kit_aim((s16)((h[3] - r->x) * 10), (s16)((r->y - h[4]) * 10), (s16)((r->z - h[5]) * 10),
            (s16)((b[0] + b[1]) / 2), -800, (s16)((b[2] + b[3]) / 2), &alpha, &beta);
    h[0] = alpha;
    h[1] = beta;
    h[2] = 0;
    changed();
}

static void new_camera(void)
{
    static const s16 head[9] = { 76, 896, 0, 260, 260, 260, 1280, 286, 239 };
    int n = s_floor->camera_count;

    if (n >= PROJECT_CAMERAS) {
        return;
    }
    memset(&s_floor->cameras[n], 0, sizeof(s_floor->cameras[n]));
    if (camera_valid()) {
        s_floor->cameras[n] = s_floor->cameras[s_camera];
        s_floor->cameras[n].head[3] = (s16)(s_floor->cameras[n].head[3] - 100);
    } else {
        memcpy(s_floor->cameras[n].head, head, sizeof(head));
        s_floor->cameras[n].views[0] = g_cur_room >= 0 ? g_cur_room : 0;
        s_floor->cameras[n].view_count = 1;
    }
    s_floor->camera_count = n + 1;
    s_camera = n;
    ed_list_follow(&s_camera);
    changed();
}

static void delete_camera(void)
{
    int n = s_floor->camera_count;

    if (!camera_valid() || n <= 1) {
        return;                         /* a floor keeps one camera */
    }
    memmove(&s_floor->cameras[s_camera], &s_floor->cameras[s_camera + 1],
            sizeof(s_floor->cameras[0]) * (size_t)(n - s_camera - 1));
    s_floor->camera_count = n - 1;
    if (s_camera >= s_floor->camera_count) {
        s_camera = s_floor->camera_count - 1;
    }
    changed();
}

static void picture_row(const struct ed_box *box)
{
    s16 x = (s16)(box->x1 + 4), y = (s16)(box->y2 - 2 * ed_line() - ed_widget_height() - 6);

    ed_check(x, y, "Boxes", &s_wires);
    if (ed_button((s16)(x + 64), y, "Export draft") && camera_valid()) {
        if (project_export_draft(project_dir(), g_cur_floor, s_floor, s_camera)) {
            snprintf(s_picture_status, sizeof(s_picture_status),
                     "Wrote backgrounds/%02d_%02d_draft.png", g_cur_floor, s_camera);
        } else {
            snprintf(s_picture_status, sizeof(s_picture_status), "%s", project_error());
        }
    }
    if (ed_button((s16)(x + 172), y, "Read pictures")) {
        s_changes++;            /* draws the preview again */
    }
    raster_set_clip(box->x1, box->y1, box->x2, box->y2);
    ed_text(x, (s16)(y + ed_widget_height() + 3), s_picture_status,
            s_own < 0 ? g_ed.accent : g_ed.grey);
    raster_reset_clip();
}

static void side(const struct ed_box *box)
{
    static const char *const names[9] = {
        "Alpha", "Beta", "Gamma", "X", "Y", "Z", "Z off", "Foc X", "Foc Y"
    };
    static const int steps[9] = { 4, 8, 4, 10, 10, 10, 20, 4, 4 };
    s16 x = (s16)(box->x1 + 4), y = (s16)(ed_panel(box, "Camera") + 3);
    s16 row = (s16)(ed_widget_height() + 2);
    int i, v, r;
    char line[48];

    if (ed_button(x, y, "New")) {
        new_camera();
    }
    if (ed_button((s16)(x + 40), y, "Delete")) {
        delete_camera();
    }
    if (ed_button((s16)(x + 104), y, "Aim at its room")) {
        if (camera_valid()) {
            aim();
        }
    }
    y = (s16)(y + row + 3);
    if (!camera_valid()) {
        ed_text(x, y, "No camera.", g_ed.grey);
        return;
    }
    for (i = 0; i < 9; i++) {
        s16 *h = s_floor->cameras[s_camera].head;

        v = h[i];
        if (ed_number((s16)(x + (i % 2) * 156), (s16)(y + (i / 2) * row), names[i], &v,
                      i < 3 ? -1024 : -32000, i < 3 ? 2048 : 32000, steps[i])) {
            h[i] = (s16)(i < 3 ? v & 0x3ff : v);
            changed();
        }
    }
    y = (s16)(y + 5 * row + 2);
    ed_text(x, (s16)(y + 2), "Shows", g_ed.grey);
    for (r = 0; r < s_floor->room_count && r < 8; r++) {
        int on = shows(s_camera, r) >= 0;

        snprintf(line, sizeof(line), "%d", r);
        if (ed_check((s16)(x + 48 + r * 32), y, line, &on)) {
            set_shows(s_camera, r, on);
            s_view_room = r;
        }
    }
    y = (s16)(y + row);
    v = shows(s_camera, s_view_room);
    if (v < 0) {
        v = s_floor->cameras[s_camera].view_count > 0 ? 0 : -1;
        s_view_room = v >= 0 ? s_floor->cameras[s_camera].views[0] : 0;
    }
    if (v >= 0) {
        int own = s_floor->cameras[s_camera].has_zone[v];
        s16 *z = s_floor->cameras[s_camera].zone[v];

        snprintf(line, sizeof(line), "Own zone in room %d", s_view_room);
        if (ed_check(x, y, line, &own)) {
            s_floor->cameras[s_camera].has_zone[v] = own;
            if (own) {
                s16 b[4];

                project_room_bounds(&s_floor->rooms[s_view_room], b);
                z[0] = b[0];
                z[1] = b[2];
                z[2] = b[1];
                z[3] = b[3];
            }
            changed();
        }
        y = (s16)(y + row);
        if (own) {
            static const char *const zn[4] = { "X1", "Z1", "X2", "Z2" };

            for (i = 0; i < 4; i++) {
                int k = z[i];

                if (ed_number((s16)(x + (i % 2) * 156), (s16)(y + (i / 2) * row), zn[i], &k,
                              -32000, 32000, 100)) {
                    z[i] = (s16)k;
                    changed();
                }
            }
        }
    }
}

static void camera_row(int index, char *out, size_t size)
{
    const s16 *h = s_floor->cameras[index].head;

    snprintf(out, size, "cam %d  %d,%d,%d  %d room%s", index, h[3], h[4], h[5],
             s_floor->cameras[index].view_count, s_floor->cameras[index].view_count == 1 ? "" : "s");
}

static void cameras_draw(void)
{
    struct ed_layout l;
    struct ed_box list, preview_box;
    s16 y;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    s_floor = ed_floor();
    if (s_floor == NULL) {
        ed_text(8, (s16)(ed_top() + 8), game_is_project() ? ed_floor_status()
                : "The cameras of a game made with the engine can be changed here;", g_ed.white);
        if (!game_is_project()) {
            ed_text(8, (s16)(ed_top() + 8 + ed_line()), "this is not one (docs/projects.md).",
                    g_ed.white);
        }
        ed_bars(8, "Tab next  F10 back");
        return;
    }
    s_map.x1 = l.bottom.x1;
    s_map.x2 = (s16)(l.bottom.x1 + 439);
    s_map.y1 = l.bottom.y1;
    s_map.y2 = l.bottom.y2;
    if (s_generation != ed_floor_generation()) {
        s_generation = ed_floor_generation();
        s_camera = 0;
        s_changes++;
        map_fit();
    }

    preview_box = l.view;
    preview(&preview_box);
    if (s_wires && camera_valid()) {
        wires(&preview_box);
    }
    side(&l.side);
    picture_row(&l.side);
    map_draw();

    list.x1 = (s16)(s_map.x2 + 2);
    list.x2 = l.bottom.x2;
    list.y1 = l.bottom.y1;
    list.y2 = l.bottom.y2;
    y = ed_panel(&list, ed_floor_dirty() ? "Cameras: changed" : "Cameras");
    ed_list(list.x1, y, list.x2, (s16)(list.y2 - 3 * (ed_widget_height() + 4) - 2),
            s_floor->camera_count, &s_camera, &s_camera_first, camera_row);
    ed_floor_buttons((s16)(list.x1 + 4), (s16)(list.y2 - 3 * (ed_widget_height() + 4) + 2));
    raster_set_clip(l.side.x1, l.side.y1, l.side.x2, l.side.y2);
    ed_text((s16)(l.side.x1 + 4), (s16)(l.side.y2 - ed_line()), ed_floor_status(), g_ed.accent);
    raster_reset_clip();
    ed_bars(8, "drag a camera on the floor  Aim turns it to its room  F10 back");
}

static void cameras_key(int sc)
{
    if (s_floor != NULL) {
        ed_list_key(sc, &s_camera, s_floor->camera_count, 10);
    }
}

const struct ed_viewer ed_view_cameras = {
    "Cameras", NULL, NULL, cameras_key, cameras_draw
};
