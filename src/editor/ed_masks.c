/*
 * ed_masks.c - the masks viewer: masks painted over a camera's picture,
 * each tied to a zone of a room (docs/projects.md).
 *
 * A mask is the part of the picture that is drawn again over an actor
 * whose box lies in the mask's zone: a pillar, a table, the edge of a
 * door the actor walks behind. The view shows the camera's background
 * with the selected mask over it in a checker of the accent colour, and
 * the other masks of the camera in grey. Drag in it to paint the mask, or
 * to rub it out with Erase on. From box fills the mask with what a
 * collision box covers in the picture.
 *
 * The bottom shows the mask's room from above with its boxes and the
 * zone; Behind sets the zone to what lies behind a box as the camera sees
 * it. The floor and the bitmaps are ed_floor's, saved and built with the
 * same buttons as the rooms and cameras.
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

static struct project_floor *s_floor;
static int s_generation = -1;
static int s_camera;
static int s_mask, s_mask_first;
static int s_erase, s_brush = 4, s_box;
static u8 s_preview[64000], s_palette[AITD_PALETTE_BYTES];
static int s_preview_camera = -1, s_preview_generation = -1;
static int s_painting;
static int s_last_x = -1, s_last_y;

static int mask_valid(void)
{
    return s_floor != NULL && s_camera < s_floor->camera_count
        && s_mask >= 0 && s_mask < s_floor->cameras[s_camera].mask_count;
}

/* ---- the picture and the painting --------------------------------------- */

static void preview(const struct ed_box *box)
{
    if (s_preview_camera != s_camera || s_preview_generation != ed_floor_generation()) {
        u8 pal6[AITD_PALETTE_BYTES];
        const u8 *overlay = game_current()->palette_overlay;
        int i;

        s_preview_camera = s_camera;
        s_preview_generation = ed_floor_generation();
        project_preview(project_dir(), g_cur_floor, s_floor, s_camera, s_preview, pal6, 0);
        if (overlay != NULL) {
            memcpy(pal6, overlay, 48);
        }
        for (i = 0; i < AITD_PALETTE_BYTES; i++) {
            s_palette[i] = (u8)(pal6[i] * 255u / 63u);
        }
    }
    ed_use_palette(s_palette);
    ed_blit_scaled(box, s_preview, 320, 200);
}

/* The camera's masks over the picture, every other pixel. */
static void overlay(const struct ed_box *box)
{
    int k, x, y, w = box->x2 - box->x1 + 1, h = box->y2 - box->y1 + 1;

    for (k = 0; k < s_floor->cameras[s_camera].mask_count; k++) {
        const u8 *bits = ed_floor_mask(s_camera, k);
        u8 colour = k == s_mask ? g_ed.accent : g_ed.grey;

        if (bits == NULL) {
            continue;
        }
        for (y = 0; y < h; y++) {
            const u8 *row = bits + (y * 200 / h) * 320;
            u8 *out = g_raster.target + (size_t)(box->y1 + y) * g_raster.pitch + box->x1;

            for (x = (y & 1); x < w; x += 2) {
                if (row[x * 320 / w]) {
                    out[x] = colour;
                }
            }
        }
    }
}

static void dab(u8 *bits, int cx, int cy)
{
    int x, y, r = s_brush;

    for (y = cy - r; y <= cy + r; y++) {
        for (x = cx - r; x <= cx + r; x++) {
            if (x >= 0 && x < 320 && y >= 0 && y < 200
                && (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) {
                bits[y * 320 + x] = (u8)!s_erase;
            }
        }
    }
}

static void paint(const struct ed_box *box)
{
    u8 *bits;
    int x, y, steps, i;

    if (ed_click(box->x1, box->y1, box->x2, box->y2)) {
        s_painting = 1;
        s_last_x = -1;
    }
    if (!g_ed_mouse.held) {
        s_painting = 0;
    }
    if (!s_painting || !mask_valid() || (bits = ed_floor_mask(s_camera, s_mask)) == NULL) {
        return;
    }
    x = (g_ed_mouse.x - box->x1) * 320 / (box->x2 - box->x1 + 1);
    y = (g_ed_mouse.y - box->y1) * 200 / (box->y2 - box->y1 + 1);
    if (s_last_x < 0) {
        s_last_x = x;
        s_last_y = y;
    }
    /* the stroke from the last place, with no gaps */
    steps = abs(x - s_last_x) > abs(y - s_last_y) ? abs(x - s_last_x) : abs(y - s_last_y);
    for (i = 0; i <= steps; i++) {
        dab(bits, s_last_x + (steps ? (x - s_last_x) * i / steps : 0),
            s_last_y + (steps ? (y - s_last_y) * i / steps : 0));
    }
    s_last_x = x;
    s_last_y = y;
    ed_floor_mask_changed(s_camera, s_mask);
}

/* ---- the room from above ------------------------------------------------- */

static struct ed_box s_plan;
static long s_cx, s_cz;
static int s_scale;

static s16 px(long x)
{
    long v = (s_plan.x1 + s_plan.x2) / 2 + (x - s_cx) / s_scale;

    return (s16)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
}

static s16 py(long z)
{
    long v = (s_plan.y1 + s_plan.y2) / 2 - (z - s_cz) / s_scale;

    return (s16)(v < -2000 ? -2000 : v > 2000 ? 2000 : v);
}

static void rect(long x1, long z1, long x2, long z2, u8 colour)
{
    s16 a = px(x1), b = px(x2), c = py(z1), d = py(z2);

    raster_line(a, c, b, c, colour);
    raster_line(b, c, b, d, colour);
    raster_line(b, d, a, d, colour);
    raster_line(a, d, a, c, colour);
}

static void plan(void)
{
    const struct wr_room *r;
    const s16 *z;
    s16 b[4];
    int i, w, h;

    ed_rect(s_plan.x1, s_plan.y1, s_plan.x2, s_plan.y2, g_ed.black);
    if (!mask_valid()) {
        return;
    }
    r = &s_floor->rooms[s_floor->cameras[s_camera].masks[s_mask].room];
    project_room_bounds(r, b);
    s_cx = (b[0] + b[1]) / 2;
    s_cz = (b[2] + b[3]) / 2;
    w = (b[1] - b[0]) / (s_plan.x2 - s_plan.x1 - 16) + 1;
    h = (b[3] - b[2]) / (s_plan.y2 - s_plan.y1 - 16) + 1;
    s_scale = w > h ? w : h;
    raster_set_clip(s_plan.x1, s_plan.y1, s_plan.x2, s_plan.y2);
    for (i = 0; i < r->hardcol_count; i++) {
        z = r->hardcol[i].zv;
        rect(z[0], z[4], z[1], z[5], i == s_box ? g_ed.white : g_ed.grey);
    }
    z = s_floor->cameras[s_camera].masks[s_mask].zone;
    rect(z[0], z[1], z[2], z[3], g_ed.accent);
    raster_reset_clip();
}

/* The zone behind box s_box as the camera sees it: from the box to the
 * room's far sides (the kit's masks use the same rule). */
static void zone_behind(void)
{
    const s16 *h = s_floor->cameras[s_camera].head;
    int room = s_floor->cameras[s_camera].masks[s_mask].room;
    const struct wr_room *r = &s_floor->rooms[room];
    s16 *zone = s_floor->cameras[s_camera].masks[s_mask].zone, b[4];
    const s16 *z;
    long cx = (long)(h[3] - r->x) * 10, cz = (long)(r->z - h[5]) * 10;

    if (s_box < 0 || s_box >= r->hardcol_count) {
        return;
    }
    z = r->hardcol[s_box].zv;
    project_room_bounds(r, b);
    zone[0] = cx > (z[0] + z[1]) / 2 ? b[0] : z[0];
    zone[2] = cx > (z[0] + z[1]) / 2 ? z[1] : b[1];
    zone[1] = cz > (z[4] + z[5]) / 2 ? b[2] : z[4];
    zone[3] = cz > (z[4] + z[5]) / 2 ? z[5] : b[3];
    ed_floor_changed();
}

/* ---- the panels ---------------------------------------------------------- */

static void mask_row(int index, char *out, size_t size)
{
    const s16 *z = s_floor->cameras[s_camera].masks[index].zone;

    snprintf(out, size, "mask %d  room %d  %d,%d..%d,%d", index,
             s_floor->cameras[s_camera].masks[index].room, z[0], z[1], z[2], z[3]);
}

static void side(const struct ed_box *box)
{
    static const char *const names[4] = { "X1", "Z1", "X2", "Z2" };
    s16 x = (s16)(box->x1 + 4), y = (s16)(ed_panel(box, "Masks") + 3);
    s16 row = (s16)(ed_widget_height() + 2);
    int cam = s_camera, room, i, v;
    u8 *bits;

    if (ed_number(x, y, "Camera", &cam, 0, s_floor->camera_count - 1, 1)) {
        s_camera = cam;
        s_mask = 0;
    }
    if (ed_button((s16)(x + 160), y, "New mask")) {
        room = s_floor->cameras[s_camera].view_count > 0 ? s_floor->cameras[s_camera].views[0] : 0;
        if ((v = ed_floor_mask_add(s_camera, room)) >= 0) {
            s_mask = v;
            ed_list_follow(&s_mask);
        }
    }
    if (ed_button((s16)(x + 240), y, "Delete") && mask_valid()) {
        ed_floor_mask_delete(s_camera, s_mask);
        if (s_mask >= s_floor->cameras[s_camera].mask_count) {
            s_mask = s_floor->cameras[s_camera].mask_count - 1;
        }
    }
    y = (s16)(y + row + 2);
    ed_list(box->x1, y, box->x2, (s16)(y + 4 * ed_line() - 1),
            s_floor->cameras[s_camera].mask_count, &s_mask, &s_mask_first, mask_row);
    y = (s16)(y + 4 * ed_line() + 3);
    if (!mask_valid()) {
        ed_text(x, y, "New mask, then paint it on the picture.", g_ed.grey);
        return;
    }
    ed_check(x, y, "Erase", &s_erase);
    ed_number((s16)(x + 72), y, "Brush", &s_brush, 0, 20, 1);
    if (ed_button((s16)(x + 248), y, "Clear") && (bits = ed_floor_mask(s_camera, s_mask)) != NULL) {
        memset(bits, 0, 64000);
        ed_floor_mask_changed(s_camera, s_mask);
    }
    y = (s16)(y + row);
    room = s_floor->cameras[s_camera].masks[s_mask].room;
    v = room;
    if (ed_number(x, y, "Room", &v, 0, s_floor->room_count - 1, 1)) {
        s_floor->cameras[s_camera].masks[s_mask].room = v;
        ed_floor_changed();
    }
    ed_number((s16)(x + 136), y, "Box", &s_box, 0, PROJECT_BOXES - 1, 1);
    y = (s16)(y + row);
    if (ed_button(x, y, "From box") && (bits = ed_floor_mask(s_camera, s_mask)) != NULL) {
        static u8 cover[64000];

        if (project_box_pixels(s_floor, s_camera, room, s_box, cover)) {
            for (i = 0; i < 64000; i++) {
                bits[i] |= cover[i];
            }
            ed_floor_mask_changed(s_camera, s_mask);
        }
    }
    if (ed_button((s16)(x + 80), y, "Zone behind box")) {
        zone_behind();
    }
    y = (s16)(y + row);
    for (i = 0; i < 4; i++) {
        s16 *z = s_floor->cameras[s_camera].masks[s_mask].zone;
        int k = z[i];

        if (ed_number((s16)(x + (i % 2) * 156), (s16)(y + (i / 2) * row), names[i], &k, -32000,
                      32000, 100)) {
            z[i] = (s16)k;
            ed_floor_changed();
        }
    }
}

static void masks_draw(void)
{
    struct ed_layout l;
    struct ed_box actions;
    s16 y;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    s_floor = ed_floor();
    if (s_floor == NULL || s_floor->camera_count == 0) {
        ed_text(8, (s16)(ed_top() + 8), game_is_project() ? ed_floor_status()
                : "The masks of a game made with the engine are painted here;", g_ed.white);
        if (!game_is_project()) {
            ed_text(8, (s16)(ed_top() + 8 + ed_line()), "this is not one (docs/projects.md).",
                    g_ed.white);
        }
        ed_bars(9, "Tab next  F10 back");
        return;
    }
    if (s_generation != ed_floor_generation()) {
        s_generation = ed_floor_generation();
        s_camera = 0;
        s_mask = 0;
    }
    if (s_camera >= s_floor->camera_count) {
        s_camera = 0;
    }
    preview(&l.view);
    overlay(&l.view);
    paint(&l.view);
    side(&l.side);

    s_plan.x1 = l.bottom.x1;
    s_plan.x2 = (s16)(l.bottom.x1 + 439);
    s_plan.y1 = (s16)(ed_panel(&l.bottom, "The mask's room: boxes, the box chosen, and the zone") + 1);
    s_plan.y2 = l.bottom.y2;
    plan();
    actions.x1 = (s16)(s_plan.x2 + 2);
    actions.x2 = l.bottom.x2;
    actions.y1 = l.bottom.y1;
    actions.y2 = l.bottom.y2;
    y = (s16)(ed_panel(&actions, ed_floor_dirty() ? "Changed" : "Saved") + 4);
    ed_floor_buttons((s16)(actions.x1 + 4), y);
    raster_set_clip(actions.x1, actions.y1, actions.x2, actions.y2);
    ed_text((s16)(actions.x1 + 4), (s16)(actions.y2 - ed_line()), ed_floor_status(), g_ed.accent);
    raster_reset_clip();
    ed_bars(9, "drag on the picture to paint  Erase rubs out  F10 back");
}

static void masks_key(int sc)
{
    if (s_floor != NULL && s_camera < s_floor->camera_count) {
        ed_list_key(sc, &s_mask, s_floor->cameras[s_camera].mask_count, 4);
    }
}

const struct ed_viewer ed_view_masks = {
    "Masks", NULL, NULL, masks_key, masks_draw
};
