/*
 * ed_game.c - the game viewer: the running game under the editor.
 *
 * The view shows the game's frame at its 4:3 shape, with the actors'
 * boxes and the current room's collision boxes and scene zones drawn
 * over it through the game's own camera (r3d.c). Click an actor in it to
 * select it.
 *
 * The side panel runs, stops and steps the game (F5, F6) and inspects the
 * selected object: an actor in play, or the object's own record when it
 * is not in play. Its position, angles, life script, life mode and
 * animation can be changed while the game runs or is stopped.
 *
 * The bottom shows the floor from above: every room's collision boxes,
 * the room links, the cameras, the actors and the objects lying on the
 * floor. It opens on the current room; drag to move it, use the wheel to
 * zoom, click a dot to select its object, or let it follow the selected
 * one. Beside the map are the floor's objects.
 *
 * Positions on the map are floor coordinates: a room's own coordinates
 * plus its position (ROOM_X, ROOM_Z, in tenths), z the other way round,
 * as zv_to_room moves boxes between rooms.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "actor.h"
#include "life.h"
#include "game.h"
#include "menu.h"
#include "palette.h"
#include "r3d.h"
#include "raster.h"
#include "subsystems.h"
#include "text.h"
#include "world.h"
#include "editor/ed_ui.h"

static int s_selected = -1;     /* object index */
static int s_boxes = 1, s_zones;
static int s_follow;
static int s_fit = 1;            /* fit the current room in the map */
static int s_scale = 24;        /* floor units per map pixel */
static s32 s_cx, s_cz;          /* the map's centre, floor coordinates */
static int s_dragging;
static s16 s_drag_x, s_drag_y;
static int s_list_first, s_list_row;
static int s_rows[1024];
static int s_row_count;

static int world_loaded(void)
{
    return g_room_data != NULL && g_floor_rooms != NULL && g_objects != NULL;
}

static struct actor *actor_of(int object)
{
    struct world_object *o = object >= 0 ? object_get(object) : NULL;

    if (o == NULL || o->actor < 0 || o->actor >= ACTOR_MAX
        || g_actors[o->actor].object != object) {
        return NULL;
    }
    return &g_actors[o->actor];
}

static const char *object_name(int object)
{
    struct world_object *o = object_get(object);
    const char *name = o != NULL && o->found_name >= 0 ? text_get_by_id(o->found_name) : NULL;

    return name != NULL ? name : "";
}

/* ---- the game's frame and what lies in it ------------------------------ */

static struct ed_box s_view;
static s16 s_z_offset;

/* A point of the current room to the view; 0 behind the camera. */
static int project(s16 x, s16 y, s16 z, s16 *sx, s16 *sy)
{
    long px, py;

    r3d_world_to_camera(x, y, z);
    if (g_r3d_z + s_z_offset <= 64) {
        return 0;
    }
    r3d_project(g_r3d_x, g_r3d_y, g_r3d_z);
    px = s_view.x1 + (long)g_r3d_screen_x * (s_view.x2 - s_view.x1 + 1) / g_screen_width;
    py = s_view.y1 + (long)g_r3d_screen_y * (s_view.y2 - s_view.y1 + 1) / g_screen_height;
    *sx = (s16)(px < -2000 ? -2000 : px > 2000 ? 2000 : px);
    *sy = (s16)(py < -2000 ? -2000 : py > 2000 ? 2000 : py);
    return 1;
}

/* A box x1 x2 y1 y2 z1 z2 of the current room, as wires. */
static void wire_box(const s16 *zv, u8 colour)
{
    static const u8 edges[12][2] = {
        { 0, 1 }, { 1, 3 }, { 3, 2 }, { 2, 0 }, { 4, 5 }, { 5, 7 },
        { 7, 6 }, { 6, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }
    };
    s16 sx[8], sy[8];
    int ok[8], i;

    for (i = 0; i < 8; i++) {
        ok[i] = project(zv[i & 1], zv[2 + ((i >> 1) & 1)], zv[4 + ((i >> 2) & 1)], &sx[i], &sy[i]);
    }
    for (i = 0; i < 12; i++) {
        int a = edges[i][0], b = edges[i][1];

        if (ok[a] && ok[b]) {
            raster_line(sx[a], sy[a], sx[b], sy[b], colour);
        }
    }
}

/* The boxes of a room's list (+0 collision, +2 scene zones), 16 bytes each. */
static void room_boxes(const u8 *room, int list_offset, int links_only, u8 colour, u8 link)
{
    const u8 *list = room + (u16)blob_s16(room, list_offset);
    int n = (u16)blob_s16(list, 0), i;

    for (i = 0; i < n; i++) {
        const u8 *r = list + 2 + i * 16;
        s16 zv[6];
        int k, type = blob_s16(r, 14);

        if (links_only && type != ZONE_ROOM_LINK) {
            continue;
        }
        for (k = 0; k < 6; k++) {
            zv[k] = blob_s16(r, k * 2);
        }
        wire_box(zv, type == ZONE_ROOM_LINK && list_offset == 2 ? link : colour);
    }
}

static void view_draw(void)
{
    u8 *frame = presented_buffer();
    struct r3d_view v;
    int i;

    ed_rect(s_view.x1, s_view.y1, s_view.x2, s_view.y2, g_ed.black);
    if (frame != NULL) {
        ed_blit_scaled(&s_view, frame, (s16)g_screen_width, (s16)g_screen_height);
    }
    if (!world_loaded()) {
        return;
    }
    r3d_view_save(&v);
    s_z_offset = v.projection[2];
    raster_set_clip(s_view.x1, s_view.y1, s_view.x2, s_view.y2);
    if (s_zones) {
        room_boxes(g_room_data, 0, 0, g_ed.grey, g_ed.grey);
        room_boxes(g_room_data, 2, 0, g_ed.dim, g_ed.select);
    }
    for (i = 0; i < ACTOR_MAX && (s_boxes || s_selected >= 0); i++) {
        const struct actor *a = &g_actors[i];

        if (a->object < 0) {
            continue;
        }
        if (a->object == s_selected) {
            wire_box(a->zv, g_ed.accent);
        } else if (s_boxes) {
            wire_box(a->zv, a->object == g_player_object ? g_ed.white : g_ed.grey);
        }
    }
    raster_reset_clip();

    /* a click picks the smallest actor drawn under the pointer */
    if (ed_click(s_view.x1, s_view.y1, s_view.x2, s_view.y2)) {
        long gx = (long)(g_ed_mouse.x - s_view.x1) * g_screen_width / (s_view.x2 - s_view.x1 + 1);
        long gy = (long)(g_ed_mouse.y - s_view.y1) * g_screen_height / (s_view.y2 - s_view.y1 + 1);
        long best = -1;

        for (i = 0; i < ACTOR_MAX; i++) {
            const struct actor *a = &g_actors[i];
            long area = (long)(a->screen[2] - a->screen[0] + 1) * (a->screen[3] - a->screen[1] + 1);

            if (a->object >= 0 && gx >= a->screen[0] && gx <= a->screen[2] && gy >= a->screen[1]
                && gy <= a->screen[3] && area > 0 && (best < 0 || area < best)) {
                best = area;
                s_selected = a->object;
                ed_list_follow(&s_list_row);
            }
        }
    }
}

/* ---- the inspector ----------------------------------------------------- */

/* Moves an actor along one axis: both positions and its box. */
static void actor_move(struct actor *a, int axis, int delta)
{
    s16 *room[3], *world[3];

    room[0] = &a->room_x;
    room[1] = &a->room_y;
    room[2] = &a->room_z;
    world[0] = &a->world_x;
    world[1] = &a->world_y;
    world[2] = &a->world_z;
    *room[axis] = (s16)(*room[axis] + delta);
    *world[axis] = (s16)(*world[axis] + delta);
    a->zv[axis * 2] = (s16)(a->zv[axis * 2] + delta);
    a->zv[axis * 2 + 1] = (s16)(a->zv[axis * 2 + 1] + delta);
}

/* anim_init works on the current actor. */
static void actor_anim(struct actor *a, int anim)
{
    struct actor *saved = g_cur_actor;
    s16 saved_index = g_cur_actor_index;

    g_cur_actor = a;
    g_cur_actor_index = (s16)(a - g_actors);
    anim_init((s16)anim, ANIM_REPEAT, -1);
    g_cur_actor = saved;
    g_cur_actor_index = saved_index;
}

/* A number field over an s16: returns the change, applied by the caller. */
static int field(s16 x, s16 y, const char *label, s16 value, int min, int max, int step)
{
    int v = value;

    ed_number(x, y, label, &v, min, max, step);
    return v - value;
}

static void inspector(const struct ed_box *box, s16 y)
{
    struct world_object *o = s_selected >= 0 ? object_get(s_selected) : NULL;
    struct actor *a = actor_of(s_selected);
    s16 x = (s16)(box->x1 + 4), x2 = (s16)(box->x1 + 160), row = (s16)(ed_widget_height() + 2);
    char line[96];
    int d, i;

    if (o == NULL) {
        ed_text(x, y, "Click an actor, a dot on the map", g_ed.grey);
        ed_text(x, (s16)(y + ed_line()), "or an object in the list.", g_ed.grey);
        return;
    }
    snprintf(line, sizeof(line), "object %d %s", s_selected, object_name(s_selected));
    ed_text(x, y, line, g_ed.accent);
    y = (s16)(y + ed_line());
    if (a != NULL) {
        snprintf(line, sizeof(line), "actor %d  floor %d room %d  body %d", (int)(a - g_actors),
                 a->stage, a->room, a->body);
    } else {
        snprintf(line, sizeof(line), "not in play  floor %d room %d  body %d", o->stage, o->room,
                 o->body);
    }
    ed_text(x, y, line, g_ed.grey);
    y = (s16)(y + ed_line() + 3);

    if (a != NULL) {
        const char *names[3] = { "X", "Y", "Z" };
        s16 pos[3];

        pos[0] = a->room_x;
        pos[1] = a->room_y;
        pos[2] = a->room_z;

        for (i = 0; i < 3; i++) {
            if ((d = field(i == 1 ? x2 : x, (s16)(y + (i == 2) * row), names[i], pos[i], -32000,
                           32000, 50)) != 0) {
                actor_move(a, i, d);
            }
        }
        if ((d = field(x2, (s16)(y + row), "Beta", a->beta, 0, 1023, 16)) != 0) {
            a->beta = (s16)((a->beta + d) & 0x3ff);
            a->rot[0] = a->rot[1] = a->beta;
        }
        y = (s16)(y + 2 * row);
        if ((d = field(x, y, "Life", a->life, -1, 2000, 1)) != 0) {
            a->life = (s16)(a->life + d);
            o->life = a->life;
        }
        if ((d = field(x2, y, "Mode", a->life_mode, 0, 3, 1)) != 0) {
            a->life_mode = (s16)(a->life_mode + d);
            o->life_mode = a->life_mode;
        }
        y = (s16)(y + row);
        if ((d = field(x, y, "Anim", a->anim, -1, 4000, 1)) != 0) {
            actor_anim(a, a->anim + d);
        }
        snprintf(line, sizeof(line), "frame %d/%d", a->frame, a->frame_count);
        ed_text(x2, (s16)(y + 2), line, g_ed.grey);
        y = (s16)(y + row);
        snprintf(line, sizeof(line), "track mode %d  number %d  at %d", a->track_mode,
                 a->track_number, a->position_in_track);
        ed_text(x, (s16)(y + 2), line, g_ed.grey);
        snprintf(line, sizeof(line), "flags %04x  hit %d  col %d", a->flags, a->hit_by,
                 a->col_by);
        ed_text(x, (s16)(y + 2 + ed_line()), line, g_ed.grey);
    } else {
        s16 *pos[3];
        const char *names[3] = { "X", "Y", "Z" };

        pos[0] = &o->x;
        pos[1] = &o->y;
        pos[2] = &o->z;

        for (i = 0; i < 3; i++) {
            if ((d = field(i == 1 ? x2 : x, (s16)(y + (i == 2) * row), names[i], *pos[i], -32000,
                           32000, 50)) != 0) {
                *pos[i] = (s16)(*pos[i] + d);
            }
        }
        if ((d = field(x2, (s16)(y + row), "Beta", o->beta, 0, 1023, 16)) != 0) {
            o->beta = (s16)((o->beta + d) & 0x3ff);
        }
        y = (s16)(y + 2 * row);
        if ((d = field(x, y, "Life", o->life, -1, 2000, 1)) != 0) {
            o->life = (s16)(o->life + d);
        }
        if ((d = field(x2, y, "Mode", o->life_mode, 0, 3, 1)) != 0) {
            o->life_mode = (s16)(o->life_mode + d);
        }
        y = (s16)(y + row);
        if ((d = field(x, y, "Anim", o->anim, -1, 4000, 1)) != 0) {
            o->anim = (s16)(o->anim + d);
        }
        y = (s16)(y + row);
        snprintf(line, sizeof(line), "track mode %d  number %d", o->track_mode, o->track_number);
        ed_text(x, (s16)(y + 2), line, g_ed.grey);
        snprintf(line, sizeof(line), "flags %04x  found %04x", o->flags, o->flags2);
        ed_text(x, (s16)(y + 2 + ed_line()), line, g_ed.grey);
    }
    y = (s16)(y + 2 * ed_line() + 6);
    if ((a != NULL ? a->life : o->life) >= 0 && ed_button(x, y, "Open its life script")) {
        ed_life_show(a != NULL ? a->life : o->life);
    }
}

/* ---- the map ----------------------------------------------------------- */

static struct ed_box s_map;

static s16 map_x(s32 x)
{
    s32 v = (s_map.x1 + s_map.x2) / 2 + (x - s_cx) / s_scale;

    return (s16)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
}

static s16 map_y(s32 z)
{
    s32 v = (s_map.y1 + s_map.y2) / 2 - (z - s_cz) / s_scale;

    return (s16)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
}

static s32 room_ox(int room)
{
    return room >= 0 && room < g_floor_room_count ? (s32)ROOM_X(g_floor_rooms[room]) * 10 : 0;
}

static s32 room_oz(int room)
{
    return room >= 0 && room < g_floor_room_count ? -(s32)ROOM_Z(g_floor_rooms[room]) * 10 : 0;
}

/* Where an object is on the floor; 0 when it is not on this floor. */
static int object_place(int object, s32 *x, s32 *z)
{
    struct world_object *o = object_get(object);
    struct actor *a = actor_of(object);

    if (a != NULL) {
        *x = a->world_x + room_ox(g_cur_room);
        *z = a->world_z + room_oz(g_cur_room);
        return 1;
    }
    if (o == NULL || o->stage != g_cur_floor || o->room < 0 || o->room >= g_floor_room_count) {
        return 0;
    }
    *x = o->x + room_ox(o->room);
    *z = o->z + room_oz(o->room);
    return 1;
}

static void map_rect(s32 x1, s32 z1, s32 x2, s32 z2, u8 colour)
{
    s16 a = map_x(x1), b = map_x(x2), c = map_y(z1), d = map_y(z2);

    raster_line(a, c, b, c, colour);
    raster_line(b, c, b, d, colour);
    raster_line(b, d, a, d, colour);
    raster_line(a, d, a, c, colour);
}

static void map_room(int room)
{
    const u8 *r = g_floor_rooms[room];
    s32 ox = room_ox(room), oz = room_oz(room);
    int pass;

    for (pass = 0; pass < 2; pass++) {
        const u8 *list = r + (u16)blob_s16(r, pass * 2);
        int n = (u16)blob_s16(list, 0), i;

        for (i = 0; i < n; i++) {
            const u8 *b = list + 2 + i * 16;
            int type = blob_s16(b, 14);
            u8 colour;

            if (pass == 1 && type != ZONE_ROOM_LINK) {
                continue;
            }
            colour = pass == 1 ? g_ed.select : room == g_cur_room ? g_ed.white : g_ed.grey;
            map_rect(ox + blob_s16(b, 0), oz + blob_s16(b, 8), ox + blob_s16(b, 2),
                     oz + blob_s16(b, 10), colour);
        }
    }
}

static void map_dot(s32 x, s32 z, int size, u8 colour)
{
    s16 px = map_x(x), py = map_y(z);

    ed_rect((s16)(px - size), (s16)(py - size), (s16)(px + size), (s16)(py + size), colour);
}

/* Centres the map on the current room's collision boxes, all in view. */
static void map_fit(void)
{
    const u8 *list = g_room_data + (u16)blob_s16(g_room_data, 0);
    int n = (u16)blob_s16(list, 0), i;
    s32 x1 = 0x7fffffff, x2 = -0x7fffffff, z1 = 0x7fffffff, z2 = -0x7fffffff;
    s32 ox = room_ox(g_cur_room), oz = room_oz(g_cur_room), w, h;

    for (i = 0; i < n; i++) {
        const u8 *b = list + 2 + i * 16;

        x1 = blob_s16(b, 0) + ox < x1 ? blob_s16(b, 0) + ox : x1;
        x2 = blob_s16(b, 2) + ox > x2 ? blob_s16(b, 2) + ox : x2;
        z1 = blob_s16(b, 8) + oz < z1 ? blob_s16(b, 8) + oz : z1;
        z2 = blob_s16(b, 10) + oz > z2 ? blob_s16(b, 10) + oz : z2;
    }
    if (n == 0) {
        return;
    }
    s_cx = (x1 + x2) / 2;
    s_cz = (z1 + z2) / 2;
    w = (x2 - x1) / (s_map.x2 - s_map.x1 - 16) + 1;
    h = (z2 - z1) / (s_map.y2 - s_map.y1 - 16) + 1;
    s_scale = w > h ? w : h;
    s_scale = s_scale < 2 ? 2 : s_scale > 400 ? 400 : s_scale;
}

static void map_draw(void)
{
    int w, i, picked = -1;
    long picked_d = 37;     /* 6 pixels, squared */
    s32 x, z;
    char line[48];

    if (!world_loaded()) {
        ed_text((s16)(s_map.x1 + 4), (s16)(s_map.y1 + 4), "No floor loaded.", g_ed.grey);
        return;
    }
    if (s_fit) {
        s_fit = 0;
        map_fit();
    }
    if (s_follow && object_place(s_selected >= 0 ? s_selected : g_player_object, &x, &z)) {
        s_cx = x;
        s_cz = z;
    }
    w = ed_wheel(s_map.x1, s_map.y1, s_map.x2, s_map.y2);
    while (w > 0 && s_scale > 2) {
        s_scale = s_scale * 4 / 5;
        w--;
    }
    while (w < 0 && s_scale < 400) {
        s_scale = s_scale * 5 / 4 + 1;
        w++;
    }

    raster_set_clip(s_map.x1, s_map.y1, s_map.x2, s_map.y2);
    for (i = 0; i < g_floor_room_count; i++) {
        if (i != g_cur_room) {
            map_room(i);
        }
    }
    if (g_cur_room >= 0 && g_cur_room < g_floor_room_count) {
        map_room(g_cur_room);
    }
    for (i = 0; i < g_floor_camera_count; i++) {
        const u8 *cam = g_floor_cameras[i];
        int current = g_cur_camera >= 0 && blob_s16(g_room_data, 12 + g_cur_camera * 2) == i;
        s16 px, py;

        if (cam == NULL) {
            continue;
        }
        px = map_x((s32)blob_s16(cam, 6) * 10);
        py = map_y(-(s32)blob_s16(cam, 10) * 10);
        raster_line((s16)(px - 3), py, (s16)(px + 3), py, current ? g_ed.accent : g_ed.dim);
        raster_line(px, (s16)(py - 3), px, (s16)(py + 3), current ? g_ed.accent : g_ed.dim);
    }
    for (i = 0; i < g_object_count; i++) {
        long dx, dy;

        if (!object_place(i, &x, &z)) {
            continue;
        }
        map_dot(x, z, i == s_selected ? 2 : 1,
                i == s_selected ? g_ed.accent
                : i == g_player_object ? g_ed.white
                : actor_of(i) != NULL ? g_ed.grey : g_ed.dim);
        dx = map_x(x) - g_ed_mouse.x;
        dy = map_y(z) - g_ed_mouse.y;
        if (dx * dx + dy * dy < picked_d) {
            picked_d = dx * dx + dy * dy;
            picked = i;
        }
    }
    raster_reset_clip();

    if (ed_click(s_map.x1, s_map.y1, s_map.x2, s_map.y2)) {
        if (picked >= 0) {
            s_selected = picked;
            ed_list_follow(&s_list_row);
        } else {
            s_dragging = 1;
            s_follow = 0;
            s_drag_x = g_ed_mouse.x;
            s_drag_y = g_ed_mouse.y;
        }
    }
    if (!g_ed_mouse.held) {
        s_dragging = 0;
    }
    if (s_dragging) {
        s_cx -= (s32)(g_ed_mouse.x - s_drag_x) * s_scale;
        s_cz += (s32)(g_ed_mouse.y - s_drag_y) * s_scale;
        s_drag_x = g_ed_mouse.x;
        s_drag_y = g_ed_mouse.y;
    }
    snprintf(line, sizeof(line), "floor %d room %d camera %d", g_cur_floor, g_cur_room,
             g_cur_camera);
    ed_text((s16)(s_map.x1 + 4), (s16)(s_map.y2 - ed_line()), line, g_ed.grey);
    ed_check((s16)(s_map.x2 - 120), (s16)(s_map.y1 + 2), "Follow", &s_follow);
    if (ed_button((s16)(s_map.x2 - 40), (s16)(s_map.y1 + 1), "Fit")) {
        s_follow = 0;
        map_fit();
    }
}

/* ---- the objects of the floor ------------------------------------------ */

static void object_row(int index, char *out, size_t size)
{
    int k = s_rows[index];
    struct world_object *o = object_get(k);

    snprintf(out, size, "%c%4d r%-3d %s", actor_of(k) != NULL ? '*' : ' ', k,
             o != NULL ? o->room : -1, object_name(k));
}

static void objects_draw(const struct ed_box *box, s16 y)
{
    int i;

    s_row_count = 0;
    s_list_row = -1;
    for (i = 0; i < g_object_count && s_row_count < (int)(sizeof(s_rows) / sizeof(s_rows[0])); i++) {
        struct world_object *o = object_get(i);

        if (o != NULL && (o->stage == g_cur_floor || actor_of(i) != NULL)) {
            if (i == s_selected) {
                s_list_row = s_row_count;
            }
            s_rows[s_row_count++] = i;
        }
    }
    if (ed_list(box->x1, y, box->x2, box->y2, s_row_count, &s_list_row, &s_list_first,
                object_row)) {
        s_selected = s_rows[s_list_row];
    }
}

/* ---- the viewer -------------------------------------------------------- */

static void game_key(int sc)
{
    if (sc == 0x19) {           /* P: the player */
        s_selected = g_player_object;
        ed_list_follow(&s_list_row);
    }
}

static void game_draw(void)
{
    struct ed_layout l;
    struct ed_box list;
    s16 y, x;

    /* the game's palette, which it may change while it runs */
    if (ed_running()) {
        memcpy(g_ed_game_palette, g_palette_buffer, sizeof(g_ed_game_palette));
    }
    ed_use_palette(g_ed_game_palette);
    ed_layout(&l);
    ed_clear(g_ed.dim);
    if (s_selected < 0 && world_loaded()) {
        s_selected = g_player_object;
    }

    s_view = l.view;
    view_draw();

    y = (s16)(ed_panel(&l.side, ed_running() ? "Game: running" : "Game: stopped") + 3);
    x = (s16)(l.side.x1 + 4);
    if (ed_button(x, y, ed_running() ? "Stop F5" : "Run F5")) {
        ed_run(!ed_running());
    }
    if (ed_button((s16)(x + 72), y, "Step F6")) {
        ed_step();
    }
    if (ed_button((s16)(x + 144), y, "Player P")) {
        s_selected = g_player_object;
        ed_list_follow(&s_list_row);
    }
    y = (s16)(y + ed_widget_height() + 2);
    ed_check(x, y, "Actor boxes", &s_boxes);
    ed_check((s16)(x + 120), y, "Room zones", &s_zones);
    y = (s16)(y + ed_widget_height() + 4);
    ed_rect(l.side.x1, (s16)(y - 3), l.side.x2, (s16)(y - 3), g_ed.dim);
    if (world_loaded()) {
        inspector(&l.side, y);
    } else {
        ed_text(x, y, "No world: start or load a game.", g_ed.grey);
    }

    s_map.x1 = l.bottom.x1;
    s_map.y1 = l.bottom.y1;
    s_map.x2 = (s16)(l.bottom.x1 + 399);
    s_map.y2 = l.bottom.y2;
    y = ed_panel(&s_map, "Floor");
    s_map.y1 = y;
    map_draw();

    list.x1 = (s16)(s_map.x2 + 2);
    list.y1 = l.bottom.y1;
    list.x2 = l.bottom.x2;
    list.y2 = l.bottom.y2;
    y = ed_panel(&list, "Objects (* in play)");
    if (world_loaded()) {
        objects_draw(&list, y);
    }

    ed_bars(0, ed_running() ? "F5 stop  F6 step  F10 back; keys play the game"
                            : "F5 run  F6 step  P player  click to select  F10 back");
}

static int s_reload;

/* The game from its start room again, with the objects, variables and
 * texts read again from the built files, as a new game starts. */
static void restart(void)
{
    int i;

    for (i = 0; i < ACTOR_MAX; i++) {
        if (g_actors[i].object >= 0) {
            world_remove_actor((s16)i);
        }
        g_actors[i].object = -1;
    }
    mem_free(g_objects);
    g_objects = NULL;
    mem_free(g_vars);
    g_vars = NULL;
    memset(g_game_vars, 0, sizeof(g_game_vars));
    hqr_flush(g_cache_body);    /* the bodies and animations may be new too */
    hqr_flush(g_cache_anim);
    world_load_objects();
    world_reset_flags();
    text_table_load(text_pak_name(), 0);
    engine_reload_font();
    g_new_floor = (s16)game_current()->start_floor;
    g_new_room = (s16)game_current()->start_room;
    s_selected = -1;
}

void ed_game_reload(int restart_game)
{
    hqr_flush(g_cache_life);    /* the scripts and tracks may have changed too */
    hqr_flush(g_cache_trak);
    g_change_floor = 1;
    g_new_floor = g_cur_floor;
    g_new_room = g_cur_room;
    if (restart_game) {
        restart();
    }
    s_reload = 1;
    ed_show(&ed_view_game);
}

static void game_open(void)
{
    s_fit = 1;
    if (s_reload) {
        s_reload = 0;
        ed_run(1);              /* the scene loop reloads the floor, and plays */
    }
}

const struct ed_viewer ed_view_game = {
    "Game", game_open, NULL, game_key, game_draw
};
