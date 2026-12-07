/*
 * kit.c - the starter kit: data a new game needs before it has art of
 * its own, made here from nothing. Nothing in it comes from the shipped
 * games.
 *
 *   kit_font        the editor's 8 x 8 font in the 1 bit font format
 *   kit_palette     a 6 bit palette of shade ramps for rooms and people
 *   kit_body        a figure of seven boxes on seven bones
 *   kit_anim_*      standing and walking for that figure
 *   kit_background  a room drawn from its collision boxes, flat shaded,
 *                   through the camera that will show it
 *   kit_aim         the camera angles that look at a point
 *
 * The formats are docs/formats.md's.
 */

#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "r3d.h"
#include "raster.h"
#include "editor/ed_ui.h"
#include "editor/kit.h"

/* ---- font ---------------------------------------------------------------- */

/* +0 first character, +2 height, +3 row stride, +6 big endian offset of
 * the character table; the bitmap at +8; a big endian word a character:
 * width << 12 | first bit. Each glyph is as wide as its last lit column. */
void kit_font_build(struct wbuf *out, const u8 *cells, int cw, int ch)
{
    enum { FIRST = 32, COUNT = KIT_FONT_CHARS };
    int width[COUNT], bit[COUNT], total = 0, stride, c, r, x;
    u8 *bitmap;
    size_t table;

    cw = cw > 15 ? 15 : cw;     /* the width is four bits */
    for (c = 0; c < COUNT; c++) {
        width[c] = 0;
        for (r = 0; r < ch; r++) {
            for (x = cw - 1; x >= 0; x--) {
                if (cells[(c * ch + r) * cw + x]) {
                    width[c] = width[c] > x + 1 ? width[c] : x + 1;
                    break;
                }
            }
        }
        bit[c] = total;
        total += width[c];
    }
    if (total > 4095) {         /* the first bit is twelve */
        out->failed = 1;
        return;
    }
    stride = (total + 7) / 8;
    bitmap = calloc((size_t)(stride * ch) + 1, 1);
    if (bitmap == NULL) {
        out->failed = 1;
        return;
    }
    for (c = 0; c < COUNT; c++) {
        for (r = 0; r < ch; r++) {
            for (x = 0; x < width[c]; x++) {
                if (cells[(c * ch + r) * cw + x]) {
                    int b = bit[c] + x;

                    bitmap[r * stride + (b >> 3)] |= (u8)(0x80 >> (b & 7));
                }
            }
        }
    }
    table = 8 + (size_t)stride * ch;
    wb_u8(out, FIRST);
    wb_u8(out, 0);
    wb_u8(out, (u8)ch);
    wb_u8(out, stride < 256 ? (u8)stride : 0);
    wb_u16(out, (u16)stride);
    wb_u16_be(out, (u16)table);
    wb_bytes(out, bitmap, (size_t)stride * ch);
    for (c = 0; c < COUNT; c++) {
        wb_u16_be(out, (u16)(width[c] << 12 | bit[c]));
    }
    free(bitmap);
}

void kit_font_cells(u8 *cells)
{
    int c, r, x;

    memset(cells, 0, KIT_FONT_CHARS * 8 * 8);
    for (c = 0; c < 95; c++) {          /* the editor's font has 32..126 */
        for (r = 0; r < 8; r++) {
            for (x = 0; x < 8; x++) {
                cells[(c * 8 + r) * 8 + x] = (u8)((g_ed_font8[c][r] >> x) & 1);
            }
        }
    }
}

void kit_font(struct wbuf *out)
{
    static u8 cells[KIT_FONT_CHARS * 8 * 8];

    kit_font_cells(cells);
    kit_font_build(out, cells, 8, 8);
}

/* ---- palette ------------------------------------------------------------- */

/* The window colours every screen shares: 1 the chosen row, 2 a panel,
 * 3 its frame, 4 the other rows (escape.c, the window frames, the title
 * menu and the inventory). */
static void interface_colours(u8 *palette)
{
    static const u8 colours[4][3] = {
        { 63, 63, 63 }, { 6, 7, 12 }, { 30, 32, 40 }, { 40, 42, 48 }
    };

    memcpy(palette + 3, colours, sizeof(colours));
}

void kit_palette(u8 *out)
{
    static const u8 ramps[KIT_RAMPS][3] = {
        { 63, 63, 63 },     /* KIT_GREY */
        { 52, 44, 34 },     /* KIT_WALL */
        { 30, 46, 34 },     /* KIT_CRATE */
        { 63, 48, 38 },     /* KIT_SKIN */
        { 56, 16, 14 },     /* KIT_SHIRT */
        { 16, 22, 44 },     /* KIT_TROUSERS */
        { 26, 16, 10 },     /* KIT_HAIR */
        { 40, 40, 52 },     /* KIT_FLOOR */
    };
    int i, k;

    memset(out, 0, AITD_PALETTE_BYTES);
    for (i = 0; i < 16; i++) {          /* 0..15: greys for the interface */
        out[i * 3] = out[i * 3 + 1] = out[i * 3 + 2] = (u8)(i * 63 / 15);
    }
    interface_colours(out);
    for (k = 0; k < KIT_RAMPS; k++) {   /* 16 shades each, dark to light */
        for (i = 0; i < 16; i++) {
            u8 *p = out + (KIT_RAMP_BASE + k * 16 + i) * 3;
            int c;

            for (c = 0; c < 3; c++) {
                p[c] = (u8)(ramps[k][c] * (i + 2) / 17);
            }
        }
    }
    for (i = 240; i < 256; i++) {
        out[i * 3] = out[i * 3 + 1] = out[i * 3 + 2] = 63;
    }
}

/* ---- the figure ---------------------------------------------------------- */

enum { BONES = 7 };

/* Bones in record order: each one's box, relative to its pivot, and the
 * joint its pivot sits on, a point of its parent. */
static const struct {
    int parent;
    s16 box[6];         /* x1 x2 y1 y2 z1 z2 */
    int colour;         /* a ramp */
} s_bones[BONES] = {
    { -1, { -150, 150, -1000, -840, -100, 100 }, KIT_TROUSERS },   /* pelvis */
    { 0, { -180, 180, -540, 0, -100, 100 }, KIT_SHIRT },           /* torso */
    { 1, { -100, 100, -240, -20, -110, 110 }, KIT_SKIN },          /* head */
    { 1, { -60, 60, 0, 600, -60, 60 }, KIT_SHIRT },                /* left arm */
    { 1, { -60, 60, 0, 600, -60, 60 }, KIT_SHIRT },                /* right arm */
    { 0, { -75, 75, 0, 860, -80, 80 }, KIT_TROUSERS },             /* left leg */
    { 0, { -75, 75, 0, 860, -80, 80 }, KIT_TROUSERS },             /* right leg */
};

/* Joints, relative to the parent's pivot: where each child's pivot is. */
static const s16 s_joints[BONES][3] = {
    { 0, 0, 0 },        /* the root's pivot: the object's position */
    { 0, -1000, 0 },    /* waist */
    { 0, -540, 0 },     /* neck */
    { -240, -500, 0 },  /* shoulders */
    { 240, -500, 0 },
    { -90, -860, 0 },   /* hips */
    { 90, -860, 0 },
};

/* A bone's points: its joint points (one per child) come first, then the
 * eight corners of its box. */
struct figure {
    int first[BONES], count[BONES], joint_point[BONES];
    s16 points[128][3];
    int point_count;
};

static void figure_layout(struct figure *f)
{
    int b, c, k;

    f->point_count = 1;     /* point 0: the root's pivot, at the origin */
    f->points[0][0] = f->points[0][1] = f->points[0][2] = 0;
    f->joint_point[0] = 0;
    for (b = 0; b < BONES; b++) {
        f->first[b] = f->point_count;
        for (c = 1; c < BONES; c++) {
            if (s_bones[c].parent == b) {
                f->joint_point[c] = f->point_count;
                for (k = 0; k < 3; k++) {
                    f->points[f->point_count][k] = s_joints[c][k];
                }
                f->point_count++;
            }
        }
        for (k = 0; k < 8; k++) {
            f->points[f->point_count][0] = s_bones[b].box[k & 1];
            f->points[f->point_count][1] = s_bones[b].box[2 + ((k >> 1) & 1)];
            f->points[f->point_count][2] = s_bones[b].box[4 + ((k >> 2) & 1)];
            f->point_count++;
        }
        f->count[b] = f->point_count - f->first[b];
    }
    /* the root owns point 0 too */
    f->first[0] = 0;
    f->count[0] += 1;
}

void kit_body(struct wbuf *out)
{
    static const u8 faces[6][4] = {
        { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 2, 6, 4 },
        { 1, 5, 7, 3 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }
    };
    struct figure f;
    int b, i, k;

    figure_layout(&f);
    wb_u16(out, 3);                     /* sorted, animated */
    wb_u16(out, (u16)-250);             /* the box the figure fills */
    wb_u16(out, 250);
    wb_u16(out, (u16)-1640);
    wb_u16(out, 0);
    wb_u16(out, (u16)-150);
    wb_u16(out, 150);
    wb_u16(out, 8);                     /* the animation state */
    for (i = 0; i < 8; i++) {
        wb_u8(out, 0);
    }
    wb_u16(out, (u16)f.point_count);
    for (i = 0; i < f.point_count; i++) {
        for (k = 0; k < 3; k++) {
            wb_u16(out, (u16)f.points[i][k]);
        }
    }
    wb_u16(out, BONES);
    for (b = 0; b < BONES; b++) {
        wb_u16(out, (u16)(b * 16));
    }
    for (b = 0; b < BONES; b++) {
        wb_u16(out, (u16)(f.first[b] * 6));
        wb_u16(out, (u16)f.count[b]);
        wb_u16(out, (u16)(f.joint_point[b] * 6));
        wb_u8(out, s_bones[b].parent < 0 ? 0xff : (u8)s_bones[b].parent);
        wb_u8(out, (u8)b);
        for (i = 0; i < 4; i++) {
            wb_u16(out, 0);             /* rotate, no angles */
        }
    }
    wb_u16(out, BONES * 6);
    for (b = 0; b < BONES; b++) {
        /* the box's corners follow the bone's joint points */
        int corners = f.first[b] + f.count[b] - 8;

        for (i = 0; i < 6; i++) {
            int shade = i == 4 ? 12 : i < 2 ? 9 : 7;

            wb_u8(out, 1);              /* polygon */
            wb_u8(out, 4);
            wb_u8(out, 0);              /* flat */
            wb_u8(out, (u8)(KIT_RAMP_BASE + s_bones[b].colour * 16 + shade));
            for (k = 0; k < 4; k++) {
                wb_u16(out, (u16)((corners + faces[i][k]) * 6));
            }
        }
    }
}

/* A frame: its duration, how far it steps, then each bone's angles. */
static void frame(struct wbuf *out, int ticks, int step_z, const s16 (*angles)[3])
{
    int b, k;

    wb_u16(out, (u16)ticks);
    wb_u16(out, 0);
    wb_u16(out, 0);
    wb_u16(out, (u16)step_z);
    for (b = 0; b < BONES; b++) {
        wb_u16(out, 0);                 /* rotate */
        for (k = 0; k < 3; k++) {
            wb_u16(out, (u16)(angles != NULL ? angles[b][k] : 0));
        }
    }
}

void kit_anim_stand(struct wbuf *out)
{
    static const s16 breathe[BONES][3] = {
        { 0, 0, 0 }, { 6, 0, 0 }, { -6, 0, 0 }, { 0, 0, 8 }, { 0, 0, -8 }, { 0, 0, 0 }, { 0, 0, 0 }
    };

    wb_u16(out, 2);
    wb_u16(out, BONES);
    frame(out, 60, 0, NULL);
    frame(out, 60, 0, breathe);
}

/* Four steps; a step is `stride` units, negative to walk backwards. The
 * engine's forward is -z: its turning (turn_towards in actor.c) takes a
 * figure at beta 0 to face -z, so a step forward is a negative z. */
void kit_anim_walk(struct wbuf *out, int stride)
{
    s16 pose[4][BONES][3];
    int f;

    memset(pose, 0, sizeof(pose));
    for (f = 0; f < 4; f++) {
        s16 swing = (s16)((f == 0 ? 1 : f == 2 ? -1 : 0) * 70);

        pose[f][3][0] = (s16)-swing;    /* arms against legs */
        pose[f][4][0] = swing;
        pose[f][5][0] = swing;
        pose[f][6][0] = (s16)-swing;
    }
    wb_u16(out, 4);
    wb_u16(out, BONES);
    for (f = 0; f < 4; f++) {
        frame(out, 9, -stride / 4, (const s16 (*)[3])pose[f]);
    }
}

/* ---- the camera and the room ------------------------------------------- */

void kit_aim(s16 x, s16 y, s16 z, s16 tx, s16 ty, s16 tz, s16 *alpha, s16 *beta)
{
    struct r3d_view saved;
    long best = 0x7fffffffL;
    int a, b;

    r3d_view_save(&saved);
    r3d_set_camera_position(x, y, z);
    /* pitch within a quarter turn either way: the other half of the
     * angles sees the same point upside down */
    for (a = -256; a <= 256; a += 4) {
        for (b = 0; b < 1024; b += 4) {
            long cost;

            r3d_set_camera_angles((s16)(a & 0x3ff), (s16)b, 0);
            r3d_world_to_camera(tx, ty, tz);
            if (g_r3d_z <= 100) {
                continue;
            }
            cost = labs(g_r3d_x) * 1000L / g_r3d_z + labs(g_r3d_y) * 1000L / g_r3d_z;
            if (cost < best) {
                best = cost;
                *alpha = (s16)(a & 0x3ff);
                *beta = (s16)b;
            }
        }
    }
    r3d_view_restore(&saved);
}

struct face {
    s16 pts[4][3];
    long depth;
    int colour, owner;
};

static int s_owner;             /* the box the faces being added belong to */

static struct face *s_faces;
static int s_face_count, s_face_capacity;
static s16 s_eye[3];

static void add_face(const s16 (*pts)[3], const s16 *normal, int colour)
{
    s16 c[3];
    long dot = 0;
    int k, i;

    for (k = 0; k < 3; k++) {
        c[k] = (s16)((pts[0][k] + pts[2][k]) / 2);
        dot += (long)(s_eye[k] - c[k]) * normal[k];
    }
    if (dot <= 0) {
        return;                         /* faces away from the camera */
    }
    if (s_face_count == s_face_capacity) {
        struct face *bigger;

        s_face_capacity = s_face_capacity == 0 ? 1024 : s_face_capacity * 2;
        bigger = realloc(s_faces, sizeof(*bigger) * (size_t)s_face_capacity);
        if (bigger == NULL) {
            return;
        }
        s_faces = bigger;
    }
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 3; k++) {
            s_faces[s_face_count].pts[i][k] = pts[i][k];
        }
    }
    r3d_world_to_camera(c[0], c[1], c[2]);
    s_faces[s_face_count].depth = g_r3d_z;
    s_faces[s_face_count].colour = colour;
    s_faces[s_face_count].owner = s_owner;
    s_face_count++;
}

/* A face of a box cut into tiles no wider than 400 units, so a tile near
 * the camera does not reach behind it, and a checker shows the distance. */
static void add_tiles(const s16 *o, const s16 *u, const s16 *v, const s16 *normal, int ramp,
                      int shade)
{
    long lu = labs(u[0]) + labs(u[1]) + labs(u[2]), lv = labs(v[0]) + labs(v[1]) + labs(v[2]);
    int nu = (int)(lu / 400) + 1, nv = (int)(lv / 400) + 1, i, j, k;

    for (i = 0; i < nu; i++) {
        for (j = 0; j < nv; j++) {
            s16 p[4][3];

            /* corners from the grid, so neighbours share them exactly */
            for (k = 0; k < 3; k++) {
                long u0 = (long)u[k] * i / nu, u1 = (long)u[k] * (i + 1) / nu;
                long v0 = (long)v[k] * j / nv, v1 = (long)v[k] * (j + 1) / nv;

                p[0][k] = (s16)(o[k] + u0 + v0);
                p[1][k] = (s16)(o[k] + u1 + v0);
                p[2][k] = (s16)(o[k] + u1 + v1);
                p[3][k] = (s16)(o[k] + u0 + v1);
            }
            add_face((const s16 (*)[3])p, normal, KIT_RAMP_BASE + ramp * 16 + shade - ((i + j) & 1));
        }
    }
}

static void add_box(const s16 *zv, int ramp, int with_bottom)
{
    s16 x1 = zv[0], x2 = zv[1], y1 = zv[2], y2 = zv[3], z1 = zv[4], z2 = zv[5];
    s16 o[3], u[3], v[3], n[3];

#define SET(a, b, c, d) (a)[0] = (b), (a)[1] = (c), (a)[2] = (d)
    SET(o, x1, y1, z1); SET(u, x2 - x1, 0, 0); SET(v, 0, 0, z2 - z1); SET(n, 0, -1, 0);
    add_tiles(o, u, v, n, ramp, 14);                    /* top (y is down) */
    if (with_bottom) {
        SET(o, x1, y2, z1); SET(n, 0, 1, 0);
        add_tiles(o, u, v, n, ramp, 4);
    }
    SET(o, x1, y1, z1); SET(u, x2 - x1, 0, 0); SET(v, 0, y2 - y1, 0); SET(n, 0, 0, -1);
    add_tiles(o, u, v, n, ramp, 10);
    SET(o, x1, y1, z2); SET(n, 0, 0, 1);
    add_tiles(o, u, v, n, ramp, 9);
    SET(o, x1, y1, z1); SET(u, 0, 0, z2 - z1); SET(n, -1, 0, 0);
    add_tiles(o, u, v, n, ramp, 8);
    SET(o, x2, y1, z1); SET(n, 1, 0, 0);
    add_tiles(o, u, v, n, ramp, 11);
#undef SET
}

static int by_depth(const void *a, const void *b)
{
    long da = ((const struct face *)a)->depth, db = ((const struct face *)b)->depth;

    return da < db ? 1 : da > db ? -1 : 0;
}

/* Fills each face in turn, far to near, in its colour or its owner. */
static void fill_faces(u8 *pixels, const struct kit_scene *scene, int owners)
{
    int i, k;

    raster_init(pixels, 320, 200);
    memset(pixels, owners ? 255 : 0, 320 * 200);
    for (i = 0; i < s_face_count; i++) {
        s16 pts[8];
        int ok = 1;

        for (k = 0; k < 4 && ok; k++) {
            r3d_world_to_camera(s_faces[i].pts[k][0], s_faces[i].pts[k][1], s_faces[i].pts[k][2]);
            if (g_r3d_z + scene->camera[6] <= 50) {
                ok = 0;
                break;
            }
            r3d_project(g_r3d_x, g_r3d_y, g_r3d_z);
            if (g_r3d_screen_x < -2000 || g_r3d_screen_x > 2000 || g_r3d_screen_y < -2000
                || g_r3d_screen_y > 2000) {
                ok = 0;
                break;
            }
            pts[k * 2] = g_r3d_screen_x;
            pts[k * 2 + 1] = g_r3d_screen_y;
        }
        if (ok) {
            raster_poly(pts, 4, 0, owners ? s_faces[i].owner : s_faces[i].colour);
        }
    }
}

void kit_background(u8 *pixels, u8 *owner, const struct kit_scene *scene)
{
    struct r3d_view saved;
    struct raster_state raster = g_raster;
    int i, k;

    r3d_view_save(&saved);
    r3d_set_camera_angles(scene->camera[0], scene->camera[1], scene->camera[2]);
    r3d_set_camera_position(scene->camera[3], scene->camera[4], scene->camera[5]);
    r3d_set_projection(160, 100, scene->camera[6], scene->camera[7], scene->camera[8]);
    for (k = 0; k < 3; k++) {
        s_eye[k] = scene->camera[3 + k];
    }
    s_face_count = 0;

    /* the floor under the room's bounds, then every box */
    {
        s16 o[3] = { 0, 0, 0 }, u[3] = { 0, 0, 0 }, v[3] = { 0, 0, 0 };
        s16 n[3] = { 0, -1, 0 };

        o[0] = scene->floor[0];
        o[2] = scene->floor[2];
        u[0] = (s16)(scene->floor[1] - scene->floor[0]);
        v[2] = (s16)(scene->floor[3] - scene->floor[2]);

        s_owner = 255;
        add_tiles(o, u, v, n, KIT_FLOOR, 9);
    }
    for (i = 0; i < scene->box_count; i++) {
        s_owner = i < 255 ? i : 254;
        add_box(scene->boxes[i], scene->ramps[i], 0);
    }
    qsort(s_faces, (size_t)s_face_count, sizeof(*s_faces), by_depth);

    fill_faces(pixels, scene, 0);
    if (owner != NULL) {
        fill_faces(owner, scene, 1);
    }
    g_raster = raster;
    r3d_view_restore(&saved);
    free(s_faces);
    s_faces = NULL;
    s_face_capacity = 0;
}

/* +0 first column, +2 first row, +4 last column, +6 last row, +8 width,
 * +10 rows; a row is a span count and (skip, copy) byte pairs. draw.c
 * steps back `width` after each row, so every row's spans add up to it. */
int kit_mask(struct wbuf *out, const u8 *owner, int id)
{
    int x1 = 320, x2 = -1, y1 = 200, y2 = -1, x, y;

    for (y = 0; y < 200; y++) {
        for (x = 0; x < 320; x++) {
            if (owner[y * 320 + x] == id) {
                x1 = x < x1 ? x : x1;
                x2 = x > x2 ? x : x2;
                y1 = y < y1 ? y : y1;
                y2 = y > y2 ? y : y2;
            }
        }
    }
    if (x2 < 0) {
        return 0;
    }
    wb_u16(out, (u16)x1);
    wb_u16(out, (u16)y1);
    wb_u16(out, (u16)x2);
    wb_u16(out, (u16)y2);
    wb_u16(out, (u16)(x2 - x1 + 1));
    wb_u16(out, (u16)(y2 - y1 + 1));
    for (y = y1; y <= y2; y++) {
        u8 spans[640];
        int n = 0;

        x = x1;
        while (x <= x2) {
            int gap = 0, len = 0;

            while (x <= x2 && owner[y * 320 + x] != id && gap < 255) {
                gap++;
                x++;
            }
            while (x <= x2 && owner[y * 320 + x] == id && len < 255) {
                len++;
                x++;
            }
            if (gap > 0 || len > 0) {
                spans[n * 2] = (u8)gap;
                spans[n * 2 + 1] = (u8)len;
                n++;
            }
        }
        wb_u16(out, (u16)n);
        wb_bytes(out, spans, (size_t)n * 2);
    }
    return 1;
}

/* ---- sound and music ----------------------------------------------------- */

static void le32_put(struct wbuf *b, u32 v)
{
    wb_u32(b, v);
}

/* A WAVE file of 8 bit mono PCM. */
void kit_wav(struct wbuf *out, const u8 *pcm, u32 n, u32 rate)
{
    wb_bytes(out, "RIFF", 4);
    le32_put(out, 36 + n + (n & 1));
    wb_bytes(out, "WAVEfmt ", 8);
    le32_put(out, 16);
    wb_u16(out, 1);             /* PCM */
    wb_u16(out, 1);             /* mono */
    le32_put(out, rate);
    le32_put(out, rate);        /* bytes a second */
    wb_u16(out, 1);             /* bytes a frame */
    wb_u16(out, 8);
    wb_bytes(out, "data", 4);
    le32_put(out, n);
    wb_bytes(out, pcm, n);
    if (n & 1) {
        wb_u8(out, 0x80);
    }
}

/* A step: a short burst of noise that dies away, low passed. */
void kit_sound_step(struct wbuf *out)
{
    enum { RATE = 11025, N = 900 };
    u8 pcm[N];
    u32 seed = 0x1234567u;
    int i, last = 0;

    for (i = 0; i < N; i++) {
        int noise, v;

        seed = seed * 1103515245u + 12345u;
        noise = (int)((seed >> 16) & 0xff) - 128;
        last = (last * 3 + noise) / 4;              /* softer */
        v = last * (N - i) / N;                     /* dying away */
        v = v * (i < 40 ? i : 40) / 40;             /* no click at the start */
        pcm[i] = (u8)(128 + v);
    }
    kit_wav(out, pcm, N, RATE);
}

static void vlq(struct wbuf *b, u32 v)
{
    u8 bytes[5];
    int n = 0;

    bytes[n++] = (u8)(v & 0x7f);
    while ((v >>= 7) != 0) {
        bytes[n++] = (u8)(0x80 | (v & 0x7f));
    }
    while (n > 0) {
        wb_u8(b, bytes[--n]);
    }
}

/* A slow tune of the kit's own, one track of General MIDI: a minor
 * arpeggio over a held low note, eight bars, to loop. */
void kit_music_tune(struct wbuf *out)
{
    static const u8 bass[8] = { 45, 45, 41, 41, 43, 43, 40, 40 };   /* A A F F G G E E */
    static const s8 chord[8][3] = {
        { 0, 3, 7 }, { 0, 3, 7 }, { 0, 4, 7 }, { 0, 4, 7 },
        { 0, 4, 7 }, { 0, 4, 7 }, { 0, 4, 7 }, { 0, 3, 7 }
    };
    static const u8 pattern[8] = { 0, 1, 2, 1, 2, 1, 0, 1 };
    struct wbuf t;
    int bar, k;

    wb_init(&t);
    /* tempo: 900000 us a quarter note, slow */
    wb_bytes(&t, "\x00\xff\x51\x03\x0d\xbb\xa0", 7);
    wb_bytes(&t, "\x00\xc0\x59", 3);         /* channel 1: a warm pad */
    wb_bytes(&t, "\x00\xc1\x0b", 3);         /* channel 2: vibraphone */
    for (bar = 0; bar < 8; bar++) {
        int root = bass[bar] + 12;

        wb_u8(&t, 0);                           /* the low note for the bar */
        wb_u8(&t, 0x90);
        wb_u8(&t, bass[bar]);
        wb_u8(&t, 60);
        for (k = 0; k < 8; k++) {               /* eight quavers above it */
            int note = root + 12 + chord[bar][pattern[k] % 3] + (k == 6 ? 12 : 0);

            vlq(&t, 0);
            wb_u8(&t, 0x91);
            wb_u8(&t, (u8)note);
            wb_u8(&t, (u8)(k == 0 ? 70 : 50));
            vlq(&t, 240);                       /* a quaver at 480 a quarter */
            wb_u8(&t, 0x81);
            wb_u8(&t, (u8)note);
            wb_u8(&t, 0);
        }
        wb_u8(&t, 0);
        wb_u8(&t, 0x80);
        wb_u8(&t, bass[bar]);
        wb_u8(&t, 0);
    }
    wb_bytes(&t, "\x00\xff\x2f\x00", 4);       /* end of track */

    wb_bytes(out, "MThd", 4);
    wb_u8(out, 0); wb_u8(out, 0); wb_u8(out, 0); wb_u8(out, 6);
    wb_u16_be(out, 0);                          /* format 0 */
    wb_u16_be(out, 1);                          /* one track */
    wb_u16_be(out, 480);                        /* ticks a quarter note */
    wb_bytes(out, "MTrk", 4);
    wb_u8(out, (u8)(t.size >> 24));
    wb_u8(out, (u8)(t.size >> 16));
    wb_u8(out, (u8)(t.size >> 8));
    wb_u8(out, (u8)t.size);
    wb_bytes(out, t.data, t.size);
    if (t.failed) {
        out->failed = 1;
    }
    wb_free(&t);
}

/* ---- the interface ------------------------------------------------------- */

/* The in-game menu's screen (escape.c draws its eight rows from y 44, 14
 * apart, centred, in colours 4 and, for the chosen one, 1 over 4): a dark
 * ground and a framed panel behind the rows; its own 6 bit palette. */
void kit_menu_picture(u8 *pixels, u8 *palette)
{
    int x, y, i;

    kit_palette(palette);               /* the rows' colours, 100 for a bar */
    for (i = 0; i < 16; i++) {          /* 16..31: the ground, dark blue-grey */
        palette[(16 + i) * 3] = (u8)(2 + i / 2);
        palette[(16 + i) * 3 + 1] = (u8)(3 + i / 2);
        palette[(16 + i) * 3 + 2] = (u8)(6 + i);
    }
    for (y = 0; y < 200; y++) {
        for (x = 0; x < 320; x++) {
            u8 c = (u8)(16 + (y * 16) / 200);

            if (x >= 64 && x < 256 && y >= 34 && y < 160) {
                c = (x == 64 || x == 255 || y == 34 || y == 159) ? 3 : 2;
            }
            pixels[y * 320 + x] = c;
        }
    }
}

/* A border colour by its distance from the outer edge: a light line, a
 * dark band, a light line again and a dark one against the inside. */
static u8 border(int d)
{
    return (u8)(d == 0 || d == 6 ? 3 : 2);
}

static void sprite_begin(struct wbuf *out, size_t table, int index, int w, int h)
{
    wb_set_u16(out, table + (size_t)index * 2, (u16)out->size);
    wb_u32(out, 0);
    wb_u16(out, (u16)w);
    wb_u16(out, (u16)h);
}

/* Each piece's pixels: the distance to the outside along x, along y (-1
 * where that side has no border) gives the colour; 0 elsewhere. */
static void sprite_border(struct wbuf *out, int w, int h, int dx_from, int dy_from)
{
    int x, y;

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            int dx = dx_from < 0 ? 99 : (dx_from == 0 ? x : w - 1 - x);
            int dy = dy_from < 0 ? 99 : (dy_from == 0 ? y : h - 1 - y);
            int d = dx < dy ? dx : dy;

            wb_u8(out, d < 8 ? border(d) : 0);
        }
    }
}

void kit_frame_bank(struct wbuf *out)
{
    /* corners top left, top right, bottom left, bottom right */
    static const int corner[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
    size_t table = out->size;
    int i, x, y;

    for (i = 0; i < KIT_FRAME_SPRITES; i++) {
        wb_u16(out, 0);
    }
    for (i = 0; i < 4; i++) {
        sprite_begin(out, table, i, 20, 20);
        sprite_border(out, 20, 20, corner[i][0], corner[i][1]);
    }
    sprite_begin(out, table, 4, 20, 8);             /* top */
    sprite_border(out, 20, 8, -1, 0);
    sprite_begin(out, table, 5, 20, 8);             /* bottom */
    sprite_border(out, 20, 8, -1, 1);
    sprite_begin(out, table, 6, 8, 20);             /* left */
    sprite_border(out, 8, 20, 0, -1);
    sprite_begin(out, table, 7, 8, 20);             /* right */
    sprite_border(out, 8, 20, 1, -1);
    sprite_begin(out, table, 8, 40, 8);             /* the plate under the middle */
    sprite_border(out, 40, 8, -1, 1);
    for (i = 9; i <= 10; i++) {                     /* arrows: 9 down, 10 up */
        sprite_begin(out, table, i, 11, 6);
        for (y = 0; y < 6; y++) {
            int row = i == 9 ? y : 5 - y;

            for (x = 0; x < 11; x++) {
                wb_u8(out, x >= row && x <= 10 - row ? 1 : 0);
            }
        }
    }
}
