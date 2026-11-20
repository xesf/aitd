/*
 * ed_rooms.c - the rooms viewer: the collision boxes and scene zones of a
 * project's rooms, from above, to change (docs/projects.md).
 *
 * It works on the floor the game is on, read from the project's
 * floorNN.txt (project_dir). The view shows the selected room from above:
 * click a box to select it, drag it to move it, drag a corner to size it.
 * The side panel has the box's values and makes, copies and deletes
 * boxes. Under them are the rooms, the room's boxes, and Save, which
 * writes floorNN.txt, and Build and play, which saves, builds the project
 * (project_pack) and reloads the floor in the game, which then runs a
 * frame in the Game viewer.
 *
 * The original games are not projects; for them the viewer says so.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "life.h"
#include "raster.h"
#include "world.h"
#include "editor/ed_ui.h"
#include "editor/project.h"

static struct project_floor *s_floor;
static int s_floor_number = -1;
static int s_room, s_room_first;
static int s_selected = -1;     /* a box: hardcol first, then the zones */
static int s_list_first;
static int s_dirty;
static char s_status[200];

/* the plan view */
static struct ed_box s_view;
static long s_cx, s_cz;
static int s_scale = 20;
static int s_drag;              /* 0 none, 1 move, 2..5 a corner */
static s16 s_drag_x, s_drag_y;

static struct wr_room *room(void)
{
    return s_floor != NULL && s_room < s_floor->room_count ? &s_floor->rooms[s_room] : NULL;
}

static int box_count(void)
{
    struct wr_room *r = room();

    return r != NULL ? r->hardcol_count + r->zone_count : 0;
}

static struct wr_box *box_at(int i, int *zone)
{
    struct wr_room *r = room();

    if (r == NULL || i < 0 || i >= box_count()) {
        return NULL;
    }
    *zone = i >= r->hardcol_count;
    return *zone ? &r->zones[i - r->hardcol_count] : &r->hardcol[i];
}

static void load(void)
{
    const char *dir = project_dir();

    s_status[0] = '\0';
    if (dir == NULL) {
        return;
    }
    if (s_floor == NULL && (s_floor = malloc(sizeof(*s_floor))) == NULL) {
        return;
    }
    if (!project_floor_load(dir, g_cur_floor, s_floor)) {
        snprintf(s_status, sizeof(s_status), "%s", project_error());
        free(s_floor);
        s_floor = NULL;
        return;
    }
    s_floor_number = g_cur_floor;
    s_room = g_cur_room >= 0 && g_cur_room < s_floor->room_count ? g_cur_room : 0;
    s_selected = -1;
    s_dirty = 0;
}

static void fit(void)
{
    s16 b[4] = { 32767, -32767, 32767, -32767 };
    struct wr_room *r = room();
    int i, n = box_count(), zone, w, h;

    for (i = 0; i < n; i++) {
        const s16 *z = box_at(i, &zone)->zv;

        b[0] = z[0] < b[0] ? z[0] : b[0];
        b[1] = z[1] > b[1] ? z[1] : b[1];
        b[2] = z[4] < b[2] ? z[4] : b[2];
        b[3] = z[5] > b[3] ? z[5] : b[3];
    }
    if (r == NULL || n == 0) {
        b[0] = b[2] = -3000;
        b[1] = b[3] = 3000;
    }
    s_cx = (b[0] + b[1]) / 2;
    s_cz = (b[2] + b[3]) / 2;
    w = (b[1] - b[0]) / (s_view.x2 - s_view.x1 - 24) + 1;
    h = (b[3] - b[2]) / (s_view.y2 - s_view.y1 - 24) + 1;
    s_scale = w > h ? w : h;
}

static void rooms_open(void)
{
    if (s_floor == NULL || s_floor_number != g_cur_floor) {
        load();
    }
    s_view.x1 = 0;
    s_view.x2 = 319;
    s_view.y1 = ed_top();
    s_view.y2 = (s16)(ed_top() + 239);
    fit();
}

static void rooms_close(void)
{
    /* the floor and its changes stay until saved or reverted */
}

/* ---- the plan ------------------------------------------------------------ */

static s16 px(long x)
{
    long v = (s_view.x1 + s_view.x2) / 2 + (x - s_cx) / s_scale;

    return (s16)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
}

static s16 py(long z)
{
    long v = (s_view.y1 + s_view.y2) / 2 - (z - s_cz) / s_scale;

    return (s16)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
}

static void outline(const s16 *z, u8 colour)
{
    s16 a = px(z[0]), b = px(z[1]), c = py(z[4]), d = py(z[5]);

    raster_line(a, c, b, c, colour);
    raster_line(b, c, b, d, colour);
    raster_line(b, d, a, d, colour);
    raster_line(a, d, a, c, colour);
}

/* The corner of the selected box under the pointer: 2..5, or 0. */
static int corner_at(const s16 *z, s16 mx, s16 my)
{
    s16 xs[2] = { px(z[0]), px(z[1]) }, ys[2] = { py(z[4]), py(z[5]) };
    int i;

    for (i = 0; i < 4; i++) {
        if (abs(mx - xs[i & 1]) <= 3 && abs(my - ys[i >> 1]) <= 3) {
            return 2 + i;
        }
    }
    return 0;
}

static void plan(void)
{
    int n = box_count(), i, zone, picked = -1;
    long picked_area = 0;
    struct wr_box *sel = box_at(s_selected, &zone);

    ed_rect(s_view.x1, s_view.y1, s_view.x2, s_view.y2, g_ed.black);
    raster_set_clip(s_view.x1, s_view.y1, s_view.x2, s_view.y2);
    for (i = 0; i < n; i++) {
        struct wr_box *b = box_at(i, &zone);

        if (i != s_selected) {
            outline(b->zv, zone ? (b->type == ZONE_ROOM_LINK ? g_ed.select : g_ed.dim) : g_ed.grey);
        }
    }
    if (sel != NULL) {
        int k;

        outline(sel->zv, g_ed.accent);
        for (k = 0; k < 4; k++) {
            s16 x = px(sel->zv[k & 1]), y = py(sel->zv[4 + (k >> 1)]);

            ed_rect((s16)(x - 2), (s16)(y - 2), (s16)(x + 2), (s16)(y + 2), g_ed.accent);
        }
    }
    /* the player, when the game is in this room */
    if (g_cur_room == s_room && g_player_actor >= 0
        && g_actors[g_player_actor].object == g_player_object) {
        const struct actor *a = &g_actors[g_player_actor];

        ed_rect((s16)(px(a->world_x) - 2), (s16)(py(a->world_z) - 2), (s16)(px(a->world_x) + 2),
                (s16)(py(a->world_z) + 2), g_ed.white);
    }
    raster_reset_clip();

    /* the mouse: a corner or the selected box to drag, else a box to pick */
    if (ed_hover(s_view.x1, s_view.y1, s_view.x2, s_view.y2) && g_ed_mouse.pressed) {
        long wx = s_cx + (long)(g_ed_mouse.x - (s_view.x1 + s_view.x2) / 2) * s_scale;
        long wz = s_cz - (long)(g_ed_mouse.y - (s_view.y1 + s_view.y2) / 2) * s_scale;

        g_ed_mouse.pressed = 0;
        s_drag = sel != NULL ? corner_at(sel->zv, g_ed_mouse.x, g_ed_mouse.y) : 0;
        if (s_drag == 0) {
            for (i = 0; i < n; i++) {
                const s16 *z = box_at(i, &zone)->zv;
                long area = (long)(z[1] - z[0]) * (z[5] - z[4]);

                if (wx >= z[0] && wx <= z[1] && wz >= z[4] && wz <= z[5]
                    && (picked < 0 || area < picked_area)) {
                    picked = i;
                    picked_area = area;
                }
            }
            if (picked >= 0) {
                s_selected = picked;
                ed_list_follow(&s_selected);
                s_drag = 1;
            }
        }
        s_drag_x = g_ed_mouse.x;
        s_drag_y = g_ed_mouse.y;
    }
    if (!g_ed_mouse.held) {
        s_drag = 0;
    }
    sel = box_at(s_selected, &zone);
    if (s_drag != 0 && sel != NULL) {
        /* whole steps of 50 units, so boxes stay on a grid */
        int dx = (g_ed_mouse.x - s_drag_x) * s_scale / 50 * 50;
        int dz = -(g_ed_mouse.y - s_drag_y) * s_scale / 50 * 50;

        if (dx != 0 || dz != 0) {
            if (s_drag == 1) {
                sel->zv[0] = (s16)(sel->zv[0] + dx);
                sel->zv[1] = (s16)(sel->zv[1] + dx);
                sel->zv[4] = (s16)(sel->zv[4] + dz);
                sel->zv[5] = (s16)(sel->zv[5] + dz);
            } else {
                int k = s_drag - 2;
                s16 *x = &sel->zv[k & 1], *z = &sel->zv[4 + (k >> 1)];

                *x = (s16)(*x + dx);
                *z = (s16)(*z + dz);
                if (sel->zv[0] > sel->zv[1]) {
                    s16 t = sel->zv[0];
                    sel->zv[0] = sel->zv[1];
                    sel->zv[1] = t;
                    s_drag = 2 + ((k ^ 1) & 3);
                }
                if (sel->zv[4] > sel->zv[5]) {
                    s16 t = sel->zv[4];
                    sel->zv[4] = sel->zv[5];
                    sel->zv[5] = t;
                    s_drag = 2 + ((k ^ 2) & 3);
                }
            }
            s_dirty = 1;
            if (dx != 0) {
                s_drag_x = (s16)(s_drag_x + dx / s_scale);
            }
            if (dz != 0) {
                s_drag_y = (s16)(s_drag_y - dz / s_scale);
            }
        }
    }
    {
        int w = ed_wheel(s_view.x1, s_view.y1, s_view.x2, s_view.y2);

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

/* ---- the panels ---------------------------------------------------------- */

static void add_box(int zone)
{
    struct wr_room *r = room();
    struct wr_box *b;
    int i;

    if (r == NULL || (zone ? r->zone_count : r->hardcol_count) >= PROJECT_BOXES) {
        return;
    }
    if (zone) {
        b = &r->zones[r->zone_count++];
        s_selected = r->hardcol_count + r->zone_count - 1;
    } else {
        /* the zones follow the boxes in the list: keep the selection on the new one */
        b = &r->hardcol[r->hardcol_count++];
        s_selected = r->hardcol_count - 1;
    }
    memset(b, 0, sizeof(*b));
    b->zv[0] = (s16)(s_cx - 400);
    b->zv[1] = (s16)(s_cx + 400);
    b->zv[2] = -800;
    b->zv[3] = 0;
    b->zv[4] = (s16)(s_cz - 400);
    b->zv[5] = (s16)(s_cz + 400);
    b->type = zone ? ZONE_LIFE : HARDCOL_BLOCK;
    for (i = 0; i < 6; i++) {
        b->zv[i] = (s16)(b->zv[i] / 50 * 50);
    }
    ed_list_follow(&s_selected);
    s_dirty = 1;
}

static void copy_box(void)
{
    int zone;
    struct wr_box *b = box_at(s_selected, &zone), copy;

    if (b == NULL) {
        return;
    }
    copy = *b;
    add_box(zone);
    b = box_at(s_selected, &zone);
    if (b != NULL) {
        *b = copy;
        b->zv[0] = (s16)(b->zv[0] + 200);
        b->zv[1] = (s16)(b->zv[1] + 200);
    }
}

static void delete_box(void)
{
    struct wr_room *r = room();
    int zone;
    struct wr_box *b = box_at(s_selected, &zone);

    if (b == NULL) {
        return;
    }
    if (zone) {
        int i = s_selected - r->hardcol_count;

        memmove(&r->zones[i], &r->zones[i + 1], sizeof(*b) * (size_t)(r->zone_count - i - 1));
        r->zone_count--;
    } else {
        memmove(&r->hardcol[s_selected], &r->hardcol[s_selected + 1],
                sizeof(*b) * (size_t)(r->hardcol_count - s_selected - 1));
        r->hardcol_count--;
    }
    if (s_selected >= box_count()) {
        s_selected = box_count() - 1;
    }
    s_dirty = 1;
}

static void inspector(const struct ed_box *side)
{
    static const char *const names[6] = { "X1", "X2", "Y1", "Y2", "Z1", "Z2" };
    s16 x = (s16)(side->x1 + 4), y = (s16)(ed_panel(side, "Box") + 3);
    s16 row = (s16)(ed_widget_height() + 3);
    int zone, i, v;
    struct wr_box *b = box_at(s_selected, &zone);
    char line[80];

    if (ed_button(x, y, "New box")) {
        add_box(0);
    }
    if (ed_button((s16)(x + 72), y, "New zone")) {
        add_box(1);
    }
    if (ed_button((s16)(x + 152), y, "Copy")) {
        copy_box();
    }
    if (ed_button((s16)(x + 200), y, "Delete")) {
        delete_box();
    }
    y = (s16)(y + row + 4);
    b = box_at(s_selected, &zone);
    if (b == NULL) {
        ed_text(x, y, "Click a box in the plan.", g_ed.grey);
        return;
    }
    snprintf(line, sizeof(line), "%s %d of room %d", zone ? "scene zone" : "collision box",
             zone ? s_selected - room()->hardcol_count : s_selected, s_room);
    ed_text(x, y, line, g_ed.accent);
    y = (s16)(y + ed_line() + 4);
    for (i = 0; i < 6; i++) {
        v = b->zv[i];
        if (ed_number((s16)(x + (i & 1) * 150), (s16)(y + (i / 2) * row), names[i], &v, -32000,
                      32000, 50)) {
            b->zv[i] = (s16)v;
            s_dirty = 1;
        }
    }
    y = (s16)(y + 3 * row);
    v = b->type;
    if (ed_number(x, y, "Type", &v, 0, 99, 1)) {
        b->type = (s16)v;
        s_dirty = 1;
    }
    v = b->param;
    if (ed_number((s16)(x + 150), y, "Param", &v, -32000, 32000, 1)) {
        b->param = (s16)v;
        s_dirty = 1;
    }
    y = (s16)(y + row + 2);
    ed_text(x, y, zone ? "0 room link (param: room), 8 material,"
                       : "3 blocks, 9 blocks and reports param,", g_ed.grey);
    ed_text(x, (s16)(y + ed_line()), zone ? "9 hard dec, 10 starts the zone life"
                                          : "10 lets the player through", g_ed.grey);
}

static void room_row(int index, char *out, size_t size)
{
    const struct wr_room *r = &s_floor->rooms[index];

    snprintf(out, size, "room %2d  %3d box %2d zone%s", index, r->hardcol_count, r->zone_count,
             index == g_cur_room ? "  *" : "");
}

static void box_row(int index, char *out, size_t size)
{
    int zone;
    const struct wr_box *b = box_at(index, &zone);

    snprintf(out, size, "%s %6d..%-6d %6d..%-6d t%d", zone ? "zone" : "box ", b->zv[0], b->zv[1],
             b->zv[4], b->zv[5], b->type);
}

static int save(void)
{
    const char *dir = project_dir();

    if (dir == NULL || s_floor == NULL || !project_floor_save(dir, s_floor_number, s_floor)) {
        snprintf(s_status, sizeof(s_status), "Not saved: %s", project_error());
        return 0;
    }
    s_dirty = 0;
    snprintf(s_status, sizeof(s_status), "Saved %s/floor%02d.txt", dir, s_floor_number);
    return 1;
}

static void build_and_play(void)
{
    const char *dir = project_dir();

    if (!save()) {
        return;
    }
    if (!project_pack(dir)) {
        snprintf(s_status, sizeof(s_status), "Not built: %s", project_error());
        return;
    }
    snprintf(s_status, sizeof(s_status), "Built %s/build", dir);
    ed_game_reload();
}

static void rooms_draw(void)
{
    struct ed_layout l;
    struct ed_box rooms_box, boxes_box, actions;
    s16 y, x;
    int old_room = s_room;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    if (!game_is_project() || project_dir() == NULL) {
        ed_text(8, (s16)(ed_top() + 8), "The rooms of a game made with the engine can be changed",
                g_ed.white);
        ed_text(8, (s16)(ed_top() + 8 + ed_line()), "here; this is not one (docs/projects.md).",
                g_ed.white);
        ed_bars(7, "Tab next  F10 back");
        return;
    }
    if (s_floor == NULL || s_floor_number != g_cur_floor) {
        load();
        fit();
    }
    if (s_floor == NULL) {
        ed_text(8, (s16)(ed_top() + 8), s_status, g_ed.accent);
        ed_bars(7, "Tab next  F10 back");
        return;
    }
    s_view = l.view;
    plan();
    inspector(&l.side);

    rooms_box.x1 = l.bottom.x1;
    rooms_box.x2 = (s16)(l.bottom.x1 + 199);
    rooms_box.y1 = l.bottom.y1;
    rooms_box.y2 = l.bottom.y2;
    y = ed_panel(&rooms_box, "Rooms (* the game's)");
    if (ed_list(rooms_box.x1, y, rooms_box.x2, rooms_box.y2, s_floor->room_count, &s_room,
                &s_room_first, room_row) || s_room != old_room) {
        s_selected = -1;
        fit();
    }
    boxes_box.x1 = (s16)(rooms_box.x2 + 2);
    boxes_box.x2 = (s16)(l.bottom.x1 + 479);
    boxes_box.y1 = l.bottom.y1;
    boxes_box.y2 = l.bottom.y2;
    y = ed_panel(&boxes_box, "Boxes and zones");
    ed_list(boxes_box.x1, y, boxes_box.x2, boxes_box.y2, box_count(), &s_selected, &s_list_first,
            box_row);
    actions.x1 = (s16)(boxes_box.x2 + 2);
    actions.x2 = l.bottom.x2;
    actions.y1 = l.bottom.y1;
    actions.y2 = l.bottom.y2;
    y = (s16)(ed_panel(&actions, s_dirty ? "Changed" : "Saved") + 4);
    x = (s16)(actions.x1 + 4);
    if (ed_button(x, y, "Save")) {
        save();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Build and play")) {
        build_and_play();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Revert")) {
        load();
        fit();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Fit")) {
        fit();
    }
    raster_set_clip(l.side.x1, l.side.y1, l.side.x2, l.side.y2);
    ed_text((s16)(l.side.x1 + 4), (s16)(l.side.y2 - ed_line()), s_status, g_ed.accent);
    raster_reset_clip();
    ed_bars(7, "click a box, drag it or a corner  wheel zoom  F10 back");
}

static void rooms_key(int sc)
{
    if (ed_list_key(sc, &s_selected, box_count(), 10)) {
        return;
    }
    if (sc == 0xd3) {           /* Delete */
        delete_box();
    }
}

const struct ed_viewer ed_view_rooms = {
    "Rooms", rooms_open, rooms_close, rooms_key, rooms_draw
};
