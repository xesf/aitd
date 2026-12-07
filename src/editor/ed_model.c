/*
 * ed_model.c - the model viewer: every body of LISTBODY.PAK drawn by the
 * engine's own renderer (r3d.c), turning, in the palette the editor found
 * on screen (the room's in the game, the menu's before it). Time Gate's
 * textured bodies get their pages and the save drum's light.
 *
 * PgUp and PgDn (or [ and ]), or the animation list, play an animation of
 * LISTANIM.PAK on a body with bones, keyframe to keyframe as the game
 * blends them (anim.c).
 *
 * The body turns in the view: drag it to turn it by hand, and use the
 * wheel to zoom. The side lists the bodies with their point, bone and
 * primitive counts, read once when the viewer opens.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "anim.h"
#include "body.h"
#include "pak.h"
#include "r3d.h"
#include "raster.h"
#include "game.h"
#include "editor/ed_ui.h"
#include "editor/project.h"

static int s_count;
static int s_entry;
static int s_loaded = -1;
static u8 *s_body;
static u32 s_size;
static struct body s_info;
static int s_parsed;
static s16 s_alpha = 0x60, s_beta;
static int s_spin = 1;
static int s_zoom = 100;        /* percent */
static int s_anim_count;
static int s_anim = -1;         /* -1: the rest pose */
static int s_anim_loaded = -1;
static u8 *s_anim_data;
static int s_key;
static int s_first, s_anim_first, s_anim_row;
static struct body_counts {
    u32 size;
    u16 points, bones, primitives;
    u8 parsed;
} *s_counts;
static int s_dragging;
static int s_preset, s_preset_shown;    /* the View drop-down */
static s16 s_drag_x, s_drag_y;

static void model_open(void)
{
    struct pak pak;
    int i;

    s_count = 0;
    if (pak_open(&pak, "LISTBODY.PAK")) {
        s_count = pak_entry_count(&pak);
        free(s_counts);
        s_counts = calloc((size_t)(s_count > 0 ? s_count : 1), sizeof(*s_counts));
        for (i = 0; i < s_count && s_counts != NULL; i++) {
            u8 *raw = pak_read_entry(&pak, i, &s_counts[i].size);
            struct body b;

            if (raw != NULL) {
                if (body_parse(raw, s_counts[i].size, &b)) {
                    s_counts[i].points = b.vertex_count;
                    s_counts[i].bones = b.bone_count;
                    s_counts[i].primitives = b.primitive_count;
                    s_counts[i].parsed = 1;
                }
                mem_free(raw);
            }
        }
        pak_close(&pak);
    }
    s_loaded = -1;
    s_anim_count = 0;
    if (pak_open(&pak, "LISTANIM.PAK")) {
        s_anim_count = pak_entry_count(&pak);
        pak_close(&pak);
    }
}

static void drop_anim(void)
{
    if (s_anim_data != NULL) {
        mem_free(s_anim_data);
        s_anim_data = NULL;
    }
    s_anim_loaded = -1;
}

static int is_project(void)
{
    return game_is_project() && project_dir() != NULL;
}

static void model_close(void)
{
    if (is_project()) {
        ed_project_models_close();
    }
    free(s_counts);
    s_counts = NULL;
    if (s_body != NULL) {
        mem_free(s_body);
        s_body = NULL;
    }
    s_loaded = -1;
    drop_anim();
}

/* A fresh copy of the body (its pose is the animation's), then keyframe 0
 * of the animation, the pose the blend starts from. */
static void start_anim(void)
{
    u32 size = 0;

    s_loaded = -1;
    if (s_body != NULL) {
        mem_free(s_body);
    }
    s_loaded = s_entry;
    s_body = pak_load("LISTBODY.PAK", s_entry, &s_size);
    s_parsed = s_body != NULL && body_parse(s_body, s_size, &s_info);
    drop_anim();
    s_key = 0;
    if (s_anim < 0 || s_body == NULL) {
        return;
    }
    s_anim_data = pak_load("LISTANIM.PAK", s_anim, &size);
    s_anim_loaded = s_anim;
    if (s_anim_data != NULL && anim_frame_count(s_anim_data) > 0) {
        anim_set_frame(0, s_anim_data, s_body);
    }
}

static void load(void)
{
    if (s_loaded == s_entry) {
        return;
    }
    start_anim();
}

static void model_key(int sc)
{
    if (is_project()) {
        ed_project_models_key(sc);
        return;
    }
    if (sc == ED_KEY_PGUP || sc == ED_KEY_PGDN || sc == 0x1a || sc == 0x1b) {
        s_anim += (sc == ED_KEY_PGDN || sc == 0x1b) ? 1 : -1;    /* also [ and ] */
        if (s_anim < -1) {
            s_anim = s_anim_count - 1;
        } else if (s_anim >= s_anim_count) {
            s_anim = -1;
        }
        start_anim();
        return;
    }
    if (ed_list_key(sc, &s_entry, s_count, 10)) {
        return;
    }
    switch (sc) {
    case ED_KEY_LEFT: s_beta = (s16)(s_beta - 16); s_spin = 0; break;
    case ED_KEY_RIGHT: s_beta = (s16)(s_beta + 16); s_spin = 0; break;
    case ED_KEY_SPACE: s_spin ^= 1; break;
    case ED_KEY_ENTER: s_alpha = (s16)((s_alpha + 0x40) & 0x3ff); break;
    case ED_KEY_PLUS: if (s_zoom < 400) s_zoom += 10; break;
    case ED_KEY_MINUS: if (s_zoom > 20) s_zoom -= 10; break;
    default: break;
    }
}

static s16 extent(void)
{
    int i, m = 200;

    for (i = 0; i < 6 && s_parsed; i++) {
        int v = s_info.bounds[i] < 0 ? -s_info.bounds[i] : s_info.bounds[i];
        if (v > m) {
            m = v;
        }
    }
    return (s16)m;
}

static void body_row(int index, char *out, size_t size)
{
    const struct body_counts *c = s_counts != NULL ? &s_counts[index] : NULL;

    if (c == NULL || c->size == 0) {
        snprintf(out, size, "%3d  empty", index);
    } else if (!c->parsed) {
        snprintf(out, size, "%3d %6u b", index, (unsigned)c->size);
    } else {
        snprintf(out, size, "%3d %6u b %4upt %2ubn %4upr", index, (unsigned)c->size,
                 c->points, c->bones, c->primitives);
    }
}

/* Row 0 is the rest pose, row n animation n - 1. */
static void anim_row(int index, char *out, size_t size)
{
    if (index == 0) {
        snprintf(out, size, "rest pose");
    } else {
        snprintf(out, size, "LISTANIM %d", index - 1);
    }
}

/* Drag to turn, the wheel to zoom. */
static void view_mouse(const struct ed_box *v)
{
    int w = ed_wheel(v->x1, v->y1, v->x2, v->y2);

    s_zoom += w * 10;
    s_zoom = s_zoom < 20 ? 20 : s_zoom > 400 ? 400 : s_zoom;
    if (ed_click(v->x1, v->y1, v->x2, v->y2)) {
        s_dragging = 1;
        s_drag_x = g_ed_mouse.x;
        s_drag_y = g_ed_mouse.y;
        s_spin = 0;
    }
    if (!g_ed_mouse.held) {
        s_dragging = 0;
    }
    if (s_dragging) {
        s_beta = (s16)((s_beta + (g_ed_mouse.x - s_drag_x) * 4) & 0x3ff);
        s_alpha = (s16)((s_alpha + (g_ed_mouse.y - s_drag_y) * 4) & 0x3ff);
        s_drag_x = g_ed_mouse.x;
        s_drag_y = g_ed_mouse.y;
    }
}

static void render(const struct ed_box *v)
{
    static const s32 light_dir[3] = { -88000, 48000, -100 };
    static const s32 light_pos[3] = { 0, 0, 0 };
    s16 cy = s_parsed ? (s16)((s_info.bounds[2] + s_info.bounds[3]) / 2) : 0;
    s32 distance = (s32)extent() * 400 / s_zoom;

    if (distance > 30000) {
        distance = 30000;
    }
    raster_set_clip(v->x1, v->y1, v->x2, v->y2);
    /* The game's focal lengths for 320 x 200, its rows stretched to 4:3. */
    r3d_set_projection((s16)((v->x1 + v->x2) / 2), (s16)((v->y1 + v->y2) / 2), 128,
                       300, 360);
    r3d_set_camera_target(0, cy, 0, s_alpha, s_beta, 0, (s16)distance);
    r3d_set_clip_y(10000);
    r3d_set_light_raw(light_dir, light_pos);
    if (s_anim_data != NULL && anim_frame_count(s_anim_data) > 0
        && anim_set_inter(s_key, s_anim_data, s_body, 0) == 1) {
        s_key = (s_key + 1) % anim_frame_count(s_anim_data);
    }
    r3d_draw_body(0, 0, 0, 0, 0, 0, s_body);
    raster_reset_clip();
}

static void model_draw(void)
{
    if (is_project()) {
        ed_project_models_draw(2);
        return;
    }
    struct ed_layout l;
    char line[128];
    s16 y, x, ctl;
    int alpha, beta;

    load();
    ed_layout(&l);
    ed_clear(g_ed.dim);

    ed_rect(l.view.x1, l.view.y1, l.view.x2, l.view.y2, g_ed.dim);
    view_mouse(&l.view);
    if (s_body != NULL) {
        render(&l.view);
    }
    if (s_spin && !s_dragging) {
        s_beta = (s16)((s_beta + 6) & 0x3ff);
    }

    y = ed_panel(&l.side, "LISTBODY.PAK");
    ed_list(l.side.x1, y, l.side.x2, l.side.y2, s_count, &s_entry, &s_first, body_row);

    /* animations on the left of the bottom, the body and the controls on the right */
    x = (s16)(l.bottom.x1 + 200);
    {
        struct ed_box anims;

        anims.x1 = l.bottom.x1;
        anims.y1 = l.bottom.y1;
        anims.x2 = (s16)(x - 2);
        anims.y2 = l.bottom.y2;
        y = ed_panel(&anims, "LISTANIM.PAK");
        s_anim_row = s_anim + 1;
        if (ed_list(anims.x1, y, anims.x2, anims.y2, s_anim_count + 1, &s_anim_row,
                    &s_anim_first, anim_row)) {
            s_anim = s_anim_row - 1;
            start_anim();
        }
    }
    {
        struct ed_box info;

        info.x1 = x;
        info.y1 = l.bottom.y1;
        info.x2 = l.bottom.x2;
        info.y2 = l.bottom.y2;
        y = (s16)(ed_panel(&info, "Body") + 3);
        x = (s16)(x + 4);
    }
    if (s_body == NULL) {
        snprintf(line, sizeof(line), "body %d of %d: empty", s_entry, s_count);
    } else if (s_parsed) {
        snprintf(line, sizeof(line), "body %d of %d, flags %04x", s_entry, s_count, s_info.flags);
    } else {
        snprintf(line, sizeof(line), "body %d of %d, %u bytes", s_entry, s_count,
                 (unsigned)s_size);
    }
    ed_text(x, y, line, g_ed.white);
    if (s_parsed) {
        snprintf(line, sizeof(line), "%u points  %u bones  %u primitives", s_info.vertex_count,
                 s_info.bone_count, s_info.primitive_count);
        ed_text(x, (s16)(y + ed_line()), line, g_ed.grey);
        snprintf(line, sizeof(line), "x %d..%d  y %d..%d  z %d..%d",
                 s_info.bounds[0], s_info.bounds[1], s_info.bounds[2],
                 s_info.bounds[3], s_info.bounds[4], s_info.bounds[5]);
        ed_text(x, (s16)(y + 2 * ed_line()), line, g_ed.grey);
    }
    if (s_anim < 0) {
        snprintf(line, sizeof(line), "rest pose (%d animations)", s_anim_count);
    } else if (s_anim_data == NULL) {
        snprintf(line, sizeof(line), "animation %d: empty", s_anim);
    } else {
        snprintf(line, sizeof(line), "animation %d: key %d of %d, %d bones%s", s_anim, s_key,
                 anim_frame_count(s_anim_data), (s16)(s_anim_data[2] | (s_anim_data[3] << 8)),
                 (s_info.flags & 2) ? "" : " (body: none)");
    }
    ed_text(x, (s16)(y + 3 * ed_line()), line, s_anim < 0 ? g_ed.grey : g_ed.accent);

    ctl = (s16)(y + 5 * ed_line());
    {
        /* angles in 1024ths of a turn; alpha tips the camera down */
        static const char *const views[] = { "Free", "Front", "Side", "Back", "Above" };
        static const s16 angles[][2] = {
            { 0x60, 0 }, { 0x40, 0 }, { 0x40, 0x100 }, { 0x40, 0x200 }, { 0x100, 0 }
        };

        if (s_preset != s_preset_shown) {
            s_preset_shown = s_preset;
            if (s_preset > 0) {
                s_alpha = angles[s_preset][0];
                s_beta = angles[s_preset][1];
                s_spin = 0;
            }
        }
        ed_text((s16)(x + 232), (s16)(ctl + 2), "View", g_ed.grey);
        ed_choice((s16)(x + 272), ctl, 80, views, 5, &s_preset);
    }
    ed_check(x, ctl, "Turn", &s_spin);
    ed_number((s16)(x + 80), ctl, "Zoom", &s_zoom, 20, 400, 10);
    alpha = s_alpha;
    beta = s_beta;
    if (ed_number(x, (s16)(ctl + ed_widget_height() + 4), "Alpha", &alpha, 0, 0x3ff, 16)) {
        s_alpha = (s16)alpha;
    }
    if (ed_number((s16)(x + 200), (s16)(ctl + ed_widget_height() + 4), "Beta", &beta, 0, 0x3ff,
                  16)) {
        s_beta = (s16)beta;
        s_spin = 0;
    }

    ed_bars(2, "Up/Dn body  PgUp/Dn anim  drag turn  wheel zoom  Spc turn");
}

const struct ed_viewer ed_view_models = {
    "Models", model_open, model_close, model_key, model_draw
};
