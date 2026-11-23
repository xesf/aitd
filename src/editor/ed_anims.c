/*
 * ed_anims.c - the models viewer of a project: its bodies and its
 * animations' key frames (docs/projects.md).
 *
 * The view turns the selected body in the pose of the selected key frame
 * of the selected animation, or plays the animation frame to frame. The
 * side panel changes the key frame: its time, how far it steps, and the
 * angles of the selected bone (1024 a turn; bone 0 takes the object's own
 * angles in the game). Under them are the bodies (bodies/NNN.body, or
 * NNN.obj with or without bones), the animations (anims/NNN.anim) and the
 * key frames; Add frame copies the selected one after it, New anim copies
 * the selected animation as the next number, or makes one frame of the
 * selected body standing when that animation's bones are not its. Save writes the animation; a
 * game reads animations when it starts, so Build and play starts it again.
 *
 * Animations are the engine's format (docs/formats.md, "Animations"): a
 * frame count, a bone count, and per frame a time, a step and, per bone,
 * a type and three values.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "anim.h"
#include "body.h"
#include "menu.h"
#include "platform.h"
#include "r3d.h"
#include "raster.h"
#include "editor/ed_ui.h"
#include "editor/project.h"
#include "editor/writer.h"

enum { MAX_FILES = 256 };

static int s_bodies[MAX_FILES], s_body_count, s_body_row, s_body_first;
/* s_anims is the animations of the selected body (the ones whose bone
 * count is its own); s_all is every file in anims/, with its bone count. */
static int s_anims[MAX_FILES], s_anim_count, s_anim_row, s_anim_first;
static int s_all[MAX_FILES], s_all_bones[MAX_FILES], s_all_count;
static int s_frame, s_frame_first, s_bone, s_scanned;
static int s_play;
static u32 s_play_since;

static u8 *s_body;              /* the selected body, posed */
static u32 s_body_size;
static int s_body_loaded = -1;
static u8 *s_anim;              /* the selected animation, being changed */
static u32 s_anim_size;
static int s_anim_loaded = -1, s_anim_dirty;
static char s_status[160];
static s16 s_beta = 0x180;

static int exists(const char *name)
{
    char path[1200];
    FILE *f;

    snprintf(path, sizeof(path), "%s/%s", project_dir(), name);
    if ((f = fopen(path, "rb")) == NULL) {
        return 0;
    }
    fclose(f);
    return 1;
}

static u8 *read_all(const char *name, u32 *size)
{
    char path[1200];
    FILE *f;
    long n;
    u8 *data;

    snprintf(path, sizeof(path), "%s/%s", project_dir(), name);
    if ((f = fopen(path, "rb")) == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc((size_t)(n > 0 ? n : 1));
    if (data != NULL && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    *size = (u32)n;
    return data;
}

static void scan(void)
{
    char name[64];
    int n;

    s_body_count = s_all_count = 0;
    for (n = 0; n < MAX_FILES; n++) {
        snprintf(name, sizeof(name), "bodies/%03d.body", n);
        if (exists(name)) {
            s_bodies[s_body_count++] = n;
        } else {
            snprintf(name, sizeof(name), "bodies/%03d.obj", n);
            if (exists(name)) {
                s_bodies[s_body_count++] = n;
            }
        }
        snprintf(name, sizeof(name), "anims/%03d.anim", n);
        if (exists(name)) {
            char path[1200];
            FILE *f;
            u8 head[4] = { 0, 0, 0, 0 };

            snprintf(path, sizeof(path), "%s/%s", project_dir(), name);
            if ((f = fopen(path, "rb")) != NULL) {
                if (fread(head, 1, 4, f) != 4) {
                    head[2] = head[3] = 0;
                }
                fclose(f);
            }
            s_all[s_all_count] = n;
            s_all_bones[s_all_count++] = head[2] | head[3] << 8;
        }
    }
    s_scanned = 1;
}

/* ---- the files ------------------------------------------------------------ */

static void load_body(int n)
{
    char name[64];
    struct wbuf b;

    free(s_body);
    s_body = NULL;
    s_body_loaded = n;
    snprintf(name, sizeof(name), "bodies/%03d.obj", n);
    if (exists(name)) {
        wb_init(&b);
        if (project_obj_body(project_dir(), name, &b)) {
            s_body = b.data;
            s_body_size = (u32)b.size;
        } else {
            snprintf(s_status, sizeof(s_status), "%s", project_error());
            wb_free(&b);
        }
        return;
    }
    snprintf(name, sizeof(name), "bodies/%03d.body", n);
    s_body = read_all(name, &s_body_size);
}

static int anim_frames(void)
{
    return s_anim != NULL && s_anim_size >= 4 ? (u16)(s_anim[0] | s_anim[1] << 8) : 0;
}

static int anim_bones(void)
{
    return s_anim != NULL && s_anim_size >= 4 ? (u16)(s_anim[2] | s_anim[3] << 8) : 0;
}

static int frame_size(void)
{
    return (anim_bones() + 1) * 8;
}

static s16 *frame_at(int f)
{
    return (s16 *)(s_anim + 4 + (size_t)f * (size_t)frame_size());
}

static int save_anim(void)
{
    char path[1200];
    FILE *f;
    int ok;

    if (s_anim_loaded < 0 || !s_anim_dirty) {
        return 1;
    }
    snprintf(path, sizeof(path), "%s/anims/%03d.anim", project_dir(), s_anim_loaded);
    if ((f = fopen(path, "wb")) == NULL) {
        snprintf(s_status, sizeof(s_status), "Cannot write anims/%03d.anim", s_anim_loaded);
        return 0;
    }
    ok = fwrite(s_anim, 1, s_anim_size, f) == s_anim_size;
    ok = fclose(f) == 0 && ok;
    if (ok) {
        s_anim_dirty = 0;
        ed_floor_restart_next();
        snprintf(s_status, sizeof(s_status), "Saved anims/%03d.anim", s_anim_loaded);
    }
    return ok;
}

static void load_anim(int n)
{
    char name[64];

    save_anim();
    free(s_anim);
    snprintf(name, sizeof(name), "anims/%03d.anim", n);
    s_anim = read_all(name, &s_anim_size);
    s_anim_loaded = n;
    s_anim_dirty = 0;
    s_frame = 0;
    s_frame_first = 0;
    if (s_anim != NULL && 4 + (u32)anim_frames() * (u32)frame_size() > s_anim_size) {
        snprintf(s_status, sizeof(s_status), "anims/%03d.anim is shorter than its frames", n);
        free(s_anim);
        s_anim = NULL;
    }
}

static void changed(void)
{
    s_anim_dirty = 1;
}

/* A copy of the selected frame after it. */
static void add_frame(void)
{
    int fs = frame_size(), n = anim_frames();
    u8 *bigger;

    if (s_anim == NULL || n >= 255) {
        return;
    }
    bigger = realloc(s_anim, s_anim_size + (u32)fs);
    if (bigger == NULL) {
        return;
    }
    s_anim = bigger;
    memmove(s_anim + 4 + (size_t)(s_frame + 1) * fs, s_anim + 4 + (size_t)s_frame * fs,
            s_anim_size - 4 - (size_t)s_frame * fs);
    s_anim_size += (u32)fs;
    n++;
    s_anim[0] = (u8)n;
    s_anim[1] = (u8)(n >> 8);
    s_frame++;
    ed_list_follow(&s_frame);
    changed();
}

static void delete_frame(void)
{
    int fs = frame_size(), n = anim_frames();

    if (s_anim == NULL || n <= 1) {
        return;
    }
    memmove(s_anim + 4 + (size_t)s_frame * fs, s_anim + 4 + (size_t)(s_frame + 1) * fs,
            s_anim_size - 4 - (size_t)(s_frame + 1) * fs);
    s_anim_size -= (u32)fs;
    n--;
    s_anim[0] = (u8)n;
    s_anim[1] = (u8)(n >> 8);
    if (s_frame >= n) {
        s_frame = n - 1;
    }
    changed();
}

/* The selected body's bone count, 0 when it is a static one. */
static int body_bones(void)
{
    struct body info;

    if (s_body == NULL || !body_parse(s_body, s_body_size, &info) || !(info.flags & 2)) {
        return 0;
    }
    return info.bone_count;
}

/* The animations that fit the selected body; the selection stays on the
 * loaded one when it is among them, else moves to the first. */
static void refilter(void)
{
    int i, bones = body_bones(), keep = -1;

    s_anim_count = 0;
    for (i = 0; i < s_all_count; i++) {
        if (bones > 0 && s_all_bones[i] == bones) {
            if (s_all[i] == s_anim_loaded) {
                keep = s_anim_count;
            }
            s_anims[s_anim_count++] = s_all[i];
        }
    }
    if (keep >= 0) {
        s_anim_row = keep;
    } else {
        s_anim_row = 0;
        s_anim_first = 0;
        if (s_anim_count > 0) {
            load_anim(s_anims[0]);
        } else {
            save_anim();
            free(s_anim);
            s_anim = NULL;
            s_anim_loaded = -1;
            s_anim_dirty = 0;
        }
    }
}

/* A copy of the selected animation as the next number; or, when its
 * bones are not the selected body's, one frame of that body standing
 * still, to pose from. */
static void new_anim(void)
{
    char path[1200], dir[1200];
    FILE *f;
    int n = s_all_count > 0 ? s_all[s_all_count - 1] + 1 : 0;
    int bones = body_bones(), rest = bones > 0 && bones != anim_bones();
    u8 *data = s_anim;
    u32 size = s_anim_size;

    if ((s_anim == NULL && !rest) || n >= MAX_FILES) {
        return;
    }
    if (rest) {
        size = 4 + (u32)(bones + 1) * 8;
        if ((data = calloc(1, size)) == NULL) {
            return;
        }
        data[0] = 1;                    /* one frame */
        data[2] = (u8)bones;
        data[4] = 60;                   /* a second */
    }
    save_anim();
    snprintf(dir, sizeof(dir), "%s/anims", project_dir());
    platform_make_dir(dir);
    snprintf(path, sizeof(path), "%s/anims/%03d.anim", project_dir(), n);
    if ((f = fopen(path, "wb")) != NULL) {
        fwrite(data, 1, size, f);
        fclose(f);
    }
    if (data != s_anim) {
        free(data);
    }
    if (f == NULL) {
        snprintf(s_status, sizeof(s_status), "Cannot write anims/%03d.anim", n);
        return;
    }
    scan();
    s_anim_loaded = n;
    refilter();
    for (s_anim_row = 0; s_anim_row < s_anim_count - 1 && s_anims[s_anim_row] != n;) {
        s_anim_row++;
    }
    ed_list_follow(&s_anim_row);
    load_anim(n);
    if (rest) {
        snprintf(s_status, sizeof(s_status), "New anims/%03d.anim: body %03d standing, %d bones", n,
                 s_body_loaded, bones);
    } else {
        snprintf(s_status, sizeof(s_status), "New anims/%03d.anim, a copy", n);
    }
}

/* ---- the view ------------------------------------------------------------- */

static void pose_and_draw(const struct ed_box *v)
{
    static const s32 light_dir[3] = { -88000, 48000, -100 };
    static const s32 light_pos[3] = { 0, 0, 0 };
    struct body info;
    int frames = anim_frames();

    ed_rect(v->x1, v->y1, v->x2, v->y2, g_ed.dim);
    if (s_body == NULL || !body_parse(s_body, s_body_size, &info)) {
        ed_text((s16)(v->x1 + 8), (s16)(v->y1 + 8), "No body", g_ed.grey);
        return;
    }
    if (s_play && frames > 0) {
        /* key frame to key frame by their times (1/60 s; the clock is 1/100 s) */
        u32 now = timer_get_ms();
        int ticks = frame_at(s_frame)[0];

        if ((now - s_play_since) * 60 / 100 >= (u32)(ticks > 0 ? ticks : 1)) {
            s_frame = (s_frame + 1) % frames;
            s_play_since = now;
        }
    }
    if ((info.flags & 2) && frames > 0 && anim_bones() == info.bone_count) {
        anim_set_frame(s_frame, s_anim, s_body);
    }
    raster_set_clip(v->x1, v->y1, v->x2, v->y2);
    r3d_set_projection((s16)((v->x1 + v->x2) / 2), (s16)((v->y1 + v->y2) / 2 + 40), 128, 300, 360);
    r3d_set_camera_target(0, -800, 0, 0x40, s_beta, 0, 3200);
    r3d_set_clip_y(10000);
    r3d_set_light_raw(light_dir, light_pos);
    r3d_draw_body(0, 0, 0, 0, 0, 0, s_body);
    raster_reset_clip();
    s_beta = (s16)((s_beta - ed_wheel(v->x1, v->y1, v->x2, v->y2) * 32) & 0x3ff);
    if (frames > 0 && (info.flags & 2) && anim_bones() != info.bone_count) {
        ed_text((s16)(v->x1 + 4), (s16)(v->y2 - ed_line()), "the animation's bones are not the body's",
                g_ed.accent);
    }
}

/* ---- the panels ------------------------------------------------------------ */

static void side(const struct ed_box *box)
{
    static const char *const names[3] = { "Alpha", "Beta", "Gamma" };
    s16 x = (s16)(box->x1 + 4), y = (s16)(ed_panel(box, s_anim_dirty ? "Key frame: changed"
                                                                     : "Key frame") + 3);
    s16 row = (s16)(ed_widget_height() + 2);
    s16 *f;
    int v, k, bones = anim_bones();
    char line[64];

    if (s_anim == NULL || anim_frames() == 0) {
        ed_text(x, y, "No animation.", g_ed.grey);
        return;
    }
    f = frame_at(s_frame);
    snprintf(line, sizeof(line), "frame %d of %d, %d bones", s_frame, anim_frames(), bones);
    ed_text(x, (s16)(y + 2), line, g_ed.accent);
    y = (s16)(y + row);
    v = f[0];
    if (ed_number(x, y, "Time", &v, 1, 600, 1)) {
        f[0] = (s16)v;
        changed();
    }
    ed_check((s16)(x + 160), y, "Play", &s_play);
    y = (s16)(y + row);
    for (k = 0; k < 3; k++) {
        static const char *const steps[3] = { "Step X", "Step Y", "Step Z" };

        v = f[1 + k];
        if (ed_number((s16)(x + (k % 2) * 156), (s16)(y + (k / 2) * row), steps[k], &v, -2000, 2000,
                      10)) {
            f[1 + k] = (s16)v;
            changed();
        }
    }
    y = (s16)(y + 2 * row + 4);
    if (s_bone >= bones) {
        s_bone = bones - 1;
    }
    ed_number(x, y, "Bone", &s_bone, 0, bones > 0 ? bones - 1 : 0, 1);
    if (bones > 0) {
        snprintf(line, sizeof(line), "type %d%s", f[4 + s_bone * 4],
                 f[4 + s_bone * 4] == 0 ? " rotate" : f[4 + s_bone * 4] == 1 ? " move" : " zoom");
        ed_text((s16)(x + 160), (s16)(y + 2), line, g_ed.grey);
        y = (s16)(y + row);
        for (k = 0; k < 3; k++) {
            v = f[4 + s_bone * 4 + 1 + k];
            if (ed_number((s16)(x + (k % 2) * 156), (s16)(y + (k / 2) * row), names[k], &v, -1024,
                          1024, 8)) {
                f[4 + s_bone * 4 + 1 + k] = (s16)v;
                changed();
            }
        }
    }
    y = (s16)(box->y2 - ed_widget_height() - ed_line() - 6);
    if (ed_button(x, y, "Add frame")) {
        add_frame();
    }
    if (ed_button((s16)(x + 80), y, "Delete frame")) {
        delete_frame();
    }
    if (ed_button((s16)(x + 184), y, "New anim")) {
        new_anim();
    }
    raster_set_clip(box->x1, box->y1, box->x2, box->y2);
    ed_text(x, (s16)(box->y2 - ed_line()), s_status, g_ed.accent);
    raster_reset_clip();
}

static void body_row(int index, char *out, size_t size)
{
    char name[64];

    snprintf(name, sizeof(name), "bodies/%03d.obj", s_bodies[index]);
    snprintf(out, size, "%03d%s", s_bodies[index], exists(name) ? " obj" : "");
}

static void anim_row(int index, char *out, size_t size)
{
    snprintf(out, size, "%c%03d", s_anims[index] == s_anim_loaded && s_anim_dirty ? '*' : ' ',
             s_anims[index]);
}

static void frame_row(int index, char *out, size_t size)
{
    const s16 *f = frame_at(index);

    snprintf(out, size, "%2d  t%-3d z%d", index, f[0], f[3]);
}

void ed_project_models_draw(int tab)
{
    struct ed_layout l;
    struct ed_box col;
    s16 y;

    ed_layout(&l);
    ed_clear(g_ed.dim);
    if (!s_scanned) {
        scan();
        if (s_body_count > 0) {
            load_body(s_bodies[0]);
        }
        refilter();
    }
    pose_and_draw(&l.view);
    side(&l.side);

    col = l.bottom;
    col.x2 = (s16)(col.x1 + 119);
    y = ed_panel(&col, "Bodies");
    if (ed_list(col.x1, y, col.x2, col.y2, s_body_count, &s_body_row, &s_body_first, body_row)) {
        load_body(s_bodies[s_body_row]);
        refilter();
    }
    col.x1 = (s16)(col.x2 + 2);
    col.x2 = (s16)(col.x1 + 119);
    y = ed_panel(&col, "Body's anims");
    if (ed_list(col.x1, y, col.x2, col.y2, s_anim_count, &s_anim_row, &s_anim_first, anim_row)) {
        load_anim(s_anims[s_anim_row]);
    }
    col.x1 = (s16)(col.x2 + 2);
    col.x2 = (s16)(col.x1 + 199);
    y = ed_panel(&col, "Key frames");
    if (s_anim != NULL) {
        ed_list(col.x1, y, col.x2, col.y2, anim_frames(), &s_frame, &s_frame_first, frame_row);
    }
    col.x1 = (s16)(col.x2 + 2);
    col.x2 = l.bottom.x2;
    y = (s16)(ed_panel(&col, "Project") + 4);
    if (ed_button((s16)(col.x1 + 4), y, "Save")) {
        save_anim();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button((s16)(col.x1 + 4), y, "Build and play") && save_anim()) {
        ed_floor_build_and_play();
    }
    raster_set_clip(col.x1, col.y1, col.x2, col.y2);
    ed_text((s16)(col.x1 + 4), (s16)(col.y2 - ed_line()), ed_floor_status(), g_ed.accent);
    raster_reset_clip();
    ed_bars(tab, "pick a body, an animation, a frame, a bone  wheel turns the view");
}

void ed_project_models_key(int sc)
{
    if (s_anim != NULL) {
        ed_list_key(sc, &s_frame, anim_frames(), 10);
    }
}

void ed_project_models_close(void)
{
    save_anim();
}
