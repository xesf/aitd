/*
 * ed_objects.c - the objects viewer: a project's objects.txt, to change
 * (docs/projects.md).
 *
 * The list shows every object; the side panel has the selected one's
 * fields (OBJETS.ITD's, docs/formats.md) and its name, the text that the
 * inventory and the messages show, from texts.txt. The bottom shows the
 * floor the game is on from above with the objects that lie on it: drag
 * one to move it. New copies the selected object; Off floor takes it off
 * every floor (floor -1), so that the numbers of the others, which the
 * scripts use, stay.
 *
 * Objects and texts are kept by ed_floor with the floor, saved with the
 * same buttons. Build and play starts the game again from its start room,
 * as the objects are read when a game starts.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "raster.h"
#include "world.h"
#include "editor/ed_ui.h"
#include "editor/project.h"

static const char *const s_labels[27] = {
    "actor", "Body", "Flags", "ZV", "FBody", "FName", "FFlag", "FLife", "X", "Y", "Z", "Alpha",
    "Beta", "Gamma", "Floor", "Room", "LMode", "Life", "ZLife", "Anim", "Frame", "AType", "NAnim",
    "TMode", "Track", "TPos", "Mark"
};

static struct project_floor *s_floor;
static int s_selected = 1, s_first;
static char s_name[256];
static int s_name_of = -2, s_name_id = -2;     /* the object and text id s_name is for */

/* the map */
static struct ed_box s_map;
static long s_cx, s_cz;
static int s_scale = 30, s_fitted = -1;
static int s_dragging;
static s16 s_drag_x, s_drag_y;

static struct wr_text_record *text_of(int id)
{
    struct wr_text_table *t = ed_texts();
    int i;

    for (i = 0; t != NULL && i < t->count; i++) {
        if (t->records[i].id == id) {
            return &t->records[i];
        }
    }
    return NULL;
}

/* A new text with the next free id; the id, or -1. */
static int new_text(void)
{
    struct wr_text_table *t = ed_texts();
    struct wr_text_record *bigger;
    int id = 0, i;

    if (t == NULL) {
        return -1;
    }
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
    return id;
}

static void object_row(int index, char *out, size_t size)
{
    int count;
    const struct world_object *o = &ed_objects(&count)[index];
    const struct wr_text_record *r = o->found_name >= 0 ? text_of(o->found_name) : NULL;

    snprintf(out, size, "%3d f%-2d r%-2d b%-3d l%-3d %s", index, o->stage, o->room, o->body,
             o->life, r != NULL && r->text != NULL ? r->text : "");
}

/* ---- the fields ---------------------------------------------------------- */

static void fields(const struct ed_box *box, struct world_object *o)
{
    s16 x = (s16)(box->x1 + 4), y = (s16)(ed_panel(box, "Object") + 3);
    s16 row = (s16)(ed_widget_height() + 1);
    struct wr_text_record *r;
    int k, slot = 0;

    for (k = 1; k < 27; k++, slot++) {
        s16 *f = (s16 *)o + k;
        int v = k == 2 ? (u16)*f : *f;

        if (ed_number((s16)(x + (slot % 2) * 158), (s16)(y + (slot / 2) * row), s_labels[k], &v,
                      k == 2 ? 0 : -32768, k == 2 ? 0xffff : 32767,
                      k >= 8 && k <= 10 ? 50 : k >= 11 && k <= 13 ? 16 : 1)) {
            *f = (s16)v;
            ed_objects_changed();
        }
    }
    y = (s16)(y + 13 * row + 4);
    /* the name: the text of found_name */
    if (s_name_of != s_selected || s_name_id != o->found_name) {
        r = o->found_name >= 0 ? text_of(o->found_name) : NULL;
        snprintf(s_name, sizeof(s_name), "%s", r != NULL && r->text != NULL ? r->text : "");
        s_name_of = s_selected;
        s_name_id = o->found_name;
    }
    ed_text(x, (s16)(y + 2), "Name", g_ed.grey);
    if (o->found_name >= 0) {
        ed_field((s16)(x + 40), y, 200, s_name, sizeof(s_name));
        r = text_of(o->found_name);
        if (r != NULL && strcmp(r->text != NULL ? r->text : "", s_name) != 0) {
            char *copy = malloc(strlen(s_name) + 1);

            if (copy != NULL) {
                strcpy(copy, s_name);
                free(r->text);
                r->text = copy;
                ed_texts_changed();
            }
        }
    } else if (ed_button((s16)(x + 40), y, "Give it a name")) {
        int id = new_text();

        if (id >= 0) {
            o->found_name = (s16)id;
            ed_objects_changed();
        }
    }
}

/* ---- the floor ----------------------------------------------------------- */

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

static void map_draw(struct world_object *objects, int count)
{
    int r, i, picked = -1;
    long picked_d = 37;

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
    for (i = 0; i < count; i++) {
        const struct world_object *o = &objects[i];
        s16 px, py;
        long dx, dy;
        int size = i == s_selected ? 2 : 1;

        if (o->stage != g_cur_floor || o->room < 0 || o->room >= s_floor->room_count) {
            continue;
        }
        px = mx(o->x + ox(o->room));
        py = my(o->z + oz(o->room));
        ed_rect((s16)(px - size), (s16)(py - size), (s16)(px + size), (s16)(py + size),
                i == s_selected ? g_ed.accent : i == g_player_object ? g_ed.white : g_ed.grey);
        dx = px - g_ed_mouse.x;
        dy = py - g_ed_mouse.y;
        if (dx * dx + dy * dy < picked_d) {
            picked_d = dx * dx + dy * dy;
            picked = i;
        }
    }
    raster_reset_clip();
    if (ed_click(s_map.x1, s_map.y1, s_map.x2, s_map.y2) && picked >= 0) {
        s_selected = picked;
        ed_list_follow(&s_selected);
        s_dragging = 1;
        s_drag_x = g_ed_mouse.x;
        s_drag_y = g_ed_mouse.y;
    }
    if (!g_ed_mouse.held) {
        s_dragging = 0;
    }
    if (s_dragging && s_selected < count) {
        int dx = (g_ed_mouse.x - s_drag_x) * s_scale / 50 * 50;
        int dz = -(g_ed_mouse.y - s_drag_y) * s_scale / 50 * 50;

        if (dx != 0 || dz != 0) {
            objects[s_selected].x = (s16)(objects[s_selected].x + dx);
            objects[s_selected].z = (s16)(objects[s_selected].z + dz);
            s_drag_x = (s16)(s_drag_x + dx / s_scale);
            s_drag_y = (s16)(s_drag_y - dz / s_scale);
            ed_objects_changed();
        }
    }
}

/* ---- the viewer ---------------------------------------------------------- */

static void objects_draw(void)
{
    struct ed_layout l;
    struct ed_box list, actions;
    struct world_object *objects;
    int count = 0, n;
    s16 y, x;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    s_floor = ed_floor();
    objects = s_floor != NULL ? ed_objects(&count) : NULL;
    if (objects == NULL) {
        ed_text(8, (s16)(ed_top() + 8), game_is_project() ? ed_floor_status()
                : "The objects of a game made with the engine can be changed here;", g_ed.white);
        if (!game_is_project()) {
            ed_text(8, (s16)(ed_top() + 8 + ed_line()), "this is not one (docs/projects.md).",
                    g_ed.white);
        }
        ed_bars(10, "Tab next  F10 back");
        return;
    }
    if (s_selected >= count) {
        s_selected = count - 1;
    }
    list = l.view;
    y = ed_panel(&list, "Objects: number, floor, room, body, life, name");
    ed_list(list.x1, y, list.x2, list.y2, count, &s_selected, &s_first, object_row);
    if (s_selected >= 0) {
        fields(&l.side, &objects[s_selected]);
    }

    s_map.x1 = l.bottom.x1;
    s_map.x2 = (s16)(l.bottom.x1 + 439);
    s_map.y1 = (s16)(ed_panel(&l.bottom, "The floor the game is on") + 1);
    s_map.y2 = l.bottom.y2;
    if (s_fitted != ed_floor_generation()) {
        s_fitted = ed_floor_generation();
        fit();
    }
    map_draw(objects, count);

    actions.x1 = (s16)(s_map.x2 + 2);
    actions.x2 = l.bottom.x2;
    actions.y1 = l.bottom.y1;
    actions.y2 = l.bottom.y2;
    y = (s16)(ed_panel(&actions, ed_floor_dirty() ? "Changed" : "Saved") + 4);
    x = (s16)(actions.x1 + 4);
    if (ed_button(x, y, "New") && s_selected >= 0) {
        n = ed_object_add(&objects[s_selected]);
        if (n >= 0) {
            objects = ed_objects(&count);
            objects[n].x = (s16)(objects[n].x + 300);
            objects[n].found_name = -1;
            s_selected = n;
            ed_list_follow(&s_selected);
        }
    }
    if (ed_button((s16)(x + 40), y, "Off floor") && s_selected >= 0) {
        objects[s_selected].stage = -1;
        objects[s_selected].room = -1;
        ed_objects_changed();
    }
    y = (s16)(y + ed_widget_height() + 6);
    ed_floor_buttons(x, y);
    raster_set_clip(actions.x1, actions.y1, actions.x2, actions.y2);
    ed_text(x, (s16)(actions.y2 - ed_line()), ed_floor_status(), g_ed.accent);
    raster_reset_clip();
    ed_bars(10, "drag an object on the floor  Build and play starts the game again");
}

static void objects_key(int sc)
{
    int count;

    if (ed_floor() != NULL && ed_objects(&count) != NULL) {
        ed_list_key(sc, &s_selected, count, 10);
    }
}

const struct ed_viewer ed_view_objects = {
    "Objects", NULL, NULL, objects_key, objects_draw
};
