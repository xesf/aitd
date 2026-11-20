/*
 * ed_floor.c - the project floor the editor's viewers change together:
 * the floor the game is on, read from the project's floorNN.txt, kept
 * with its changes until it is saved or reverted, and built and played
 * (project.c), with the bitmaps of its painted masks, and the project's
 * objects and texts, which are not a floor's but are saved and built with
 * it.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "platform.h"
#include "world.h"
#include "editor/ed_ui.h"
#include "editor/project.h"
#include "editor/writer.h"
#include "editor/kit.h"

static struct project_floor *s_floor;
static int s_number = -1;
static int s_dirty;
static int s_generation;
static char s_status[200];

/* objects.txt and texts.txt, read when first asked for */
static struct world_object *s_objects;
static int s_object_count = -1;
static struct wr_text_table s_texts;
static int s_texts_loaded;
static int s_objects_dirty, s_texts_dirty;
static int s_restart;           /* objects or texts saved: the game starts again */

/* font.png, read when first asked for */
static u8 *s_font;
static int s_font_w, s_font_h, s_font_loaded, s_font_dirty;

/* painted masks, read when first asked for */
static u8 *s_bits[PROJECT_CAMERAS][PROJECT_MASKS];
static int s_bits_dirty[PROJECT_CAMERAS][PROJECT_MASKS];
static int s_gone[PROJECT_CAMERAS];     /* mask files past the count to remove */

static void drop_masks(void)
{
    int c, k;

    for (c = 0; c < PROJECT_CAMERAS; c++) {
        for (k = 0; k < PROJECT_MASKS; k++) {
            free(s_bits[c][k]);
            s_bits[c][k] = NULL;
            s_bits_dirty[c][k] = 0;
        }
        s_gone[c] = 0;
    }
}

static void load(void)
{
    const char *dir = project_dir();

    s_status[0] = '\0';
    s_dirty = 0;
    s_generation++;
    drop_masks();
    s_object_count = -1;
    s_objects_dirty = 0;
    s_font_loaded = 0;
    s_font_dirty = 0;
    if (s_texts_loaded) {
        text_table_release(&s_texts);
        s_texts_loaded = 0;
    }
    s_texts_dirty = 0;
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
    s_number = g_cur_floor;
}

struct project_floor *ed_floor(void)
{
    if (!game_is_project() || project_dir() == NULL) {
        return NULL;
    }
    if (s_floor == NULL || s_number != g_cur_floor) {
        load();
    }
    return s_floor;
}

int ed_floor_generation(void)
{
    return s_generation;
}

void ed_floor_changed(void)
{
    s_dirty = 1;
}

int ed_floor_dirty(void)
{
    return s_dirty;
}

const char *ed_floor_status(void)
{
    return s_status;
}

struct world_object *ed_objects(int *count)
{
    if (ed_floor() == NULL) {
        return NULL;
    }
    if (s_objects == NULL
        && (s_objects = malloc(sizeof(*s_objects) * ED_OBJECTS_MAX)) == NULL) {
        return NULL;
    }
    if (s_object_count < 0) {
        s_object_count = project_objects_load(project_dir(), s_objects, ED_OBJECTS_MAX);
        if (s_object_count < 0) {
            snprintf(s_status, sizeof(s_status), "%s", project_error());
            return NULL;
        }
    }
    *count = s_object_count;
    return s_objects;
}

int ed_object_add(const struct world_object *like)
{
    int n;

    if (ed_objects(&n) == NULL || n >= ED_OBJECTS_MAX) {
        return -1;
    }
    if (like != NULL) {
        s_objects[n] = *like;
    } else {
        project_object_default(&s_objects[n]);
    }
    s_object_count = n + 1;
    ed_objects_changed();
    return n;
}

void ed_objects_changed(void)
{
    s_objects_dirty = 1;
    s_dirty = 1;
}

struct wr_text_table *ed_texts(void)
{
    if (ed_floor() == NULL) {
        return NULL;
    }
    if (!s_texts_loaded) {
        if (!project_texts_load(project_dir(), &s_texts)) {
            snprintf(s_status, sizeof(s_status), "%s", project_error());
            return NULL;
        }
        s_texts_loaded = 1;
    }
    return &s_texts;
}

u8 *ed_font(int *cw, int *ch)
{
    if (ed_floor() == NULL) {
        return NULL;
    }
    if (s_font == NULL
        && (s_font = malloc(KIT_FONT_CHARS * PROJECT_GLYPH * PROJECT_GLYPH)) == NULL) {
        return NULL;
    }
    if (!s_font_loaded) {
        if (project_font_load(project_dir(), s_font, &s_font_w, &s_font_h) < 0) {
            snprintf(s_status, sizeof(s_status), "%s", project_error());
            return NULL;
        }
        s_font_loaded = 1;
    }
    *cw = s_font_w;
    *ch = s_font_h;
    return s_font;
}

void ed_font_resize(int cw, int ch)
{
    static u8 old[KIT_FONT_CHARS * PROJECT_GLYPH * PROJECT_GLYPH];
    int c, x, y;

    if (s_font == NULL || cw < 1 || ch < 1 || cw > 15 || ch > PROJECT_GLYPH) {
        return;
    }
    memcpy(old, s_font, sizeof(old));
    memset(s_font, 0, sizeof(old));
    for (c = 0; c < KIT_FONT_CHARS; c++) {
        for (y = 0; y < ch && y < s_font_h; y++) {
            for (x = 0; x < cw && x < s_font_w; x++) {
                s_font[(c * ch + y) * cw + x] = old[(c * s_font_h + y) * s_font_w + x];
            }
        }
    }
    s_font_w = cw;
    s_font_h = ch;
    ed_font_changed();
}

void ed_font_changed(void)
{
    s_font_dirty = 1;
    s_dirty = 1;
}

void ed_texts_changed(void)
{
    s_texts_dirty = 1;
    s_dirty = 1;
}

u8 *ed_floor_mask(int c, int k)
{
    if (s_floor == NULL || c < 0 || c >= PROJECT_CAMERAS || k < 0 || k >= PROJECT_MASKS) {
        return NULL;
    }
    if (s_bits[c][k] == NULL && (s_bits[c][k] = malloc(64000)) != NULL
        && project_mask_load(project_dir(), s_number, c, k, s_bits[c][k]) < 0) {
        snprintf(s_status, sizeof(s_status), "%s", project_error());
    }
    return s_bits[c][k];
}

void ed_floor_mask_changed(int c, int k)
{
    s_bits_dirty[c][k] = 1;
    s_dirty = 1;
}

int ed_floor_mask_add(int c, int room)
{
    int k;

    if (s_floor == NULL || s_floor->cameras[c].mask_count >= PROJECT_MASKS) {
        return -1;
    }
    k = s_floor->cameras[c].mask_count++;
    s_floor->cameras[c].masks[k].room = room;
    memset(s_floor->cameras[c].masks[k].zone, 0, sizeof(s_floor->cameras[c].masks[k].zone));
    free(s_bits[c][k]);
    s_bits[c][k] = calloc(64000, 1);
    ed_floor_mask_changed(c, k);
    return k;
}

void ed_floor_mask_delete(int c, int k)
{
    int n, i;

    if (s_floor == NULL || k < 0 || k >= s_floor->cameras[c].mask_count) {
        return;
    }
    n = s_floor->cameras[c].mask_count;
    for (i = k + 1; i < n; i++) {
        ed_floor_mask(c, i);            /* read before the numbers shift */
    }
    free(s_bits[c][k]);
    for (i = k; i < n - 1; i++) {
        s_floor->cameras[c].masks[i] = s_floor->cameras[c].masks[i + 1];
        s_bits[c][i] = s_bits[c][i + 1];
        s_bits_dirty[c][i] = 1;
    }
    s_bits[c][n - 1] = NULL;
    s_bits_dirty[c][n - 1] = 0;
    s_floor->cameras[c].mask_count = n - 1;
    s_gone[c] = s_gone[c] > n ? s_gone[c] : n;
    s_dirty = 1;
}

int ed_floor_save(void)
{
    const char *dir = project_dir();
    int c, k;

    ed_floor();                 /* a tab that is not the floor's may build first */
    if (dir == NULL || s_floor == NULL || !project_floor_save(dir, s_number, s_floor)) {
        snprintf(s_status, sizeof(s_status), "Not saved: %s", project_error());
        return 0;
    }
    for (c = 0; c < s_floor->camera_count; c++) {
        for (k = 0; k < s_floor->cameras[c].mask_count; k++) {
            if (s_bits_dirty[c][k] && s_bits[c][k] != NULL) {
                if (!project_mask_save(dir, s_number, c, k, s_bits[c][k])) {
                    snprintf(s_status, sizeof(s_status), "Not saved: %s", project_error());
                    return 0;
                }
                s_bits_dirty[c][k] = 0;
            }
        }
        /* the files of deleted masks past the new count */
        for (k = s_floor->cameras[c].mask_count; k < s_gone[c]; k++) {
            char name[64], path[1200];

            project_mask_name(name, sizeof(name), s_number, c, k);
            snprintf(path, sizeof(path), "%s/%s", dir, name);
            remove(path);
        }
        s_gone[c] = 0;
    }
    if (s_objects_dirty && s_object_count >= 0) {
        if (!project_objects_save(dir, s_objects, s_object_count)) {
            snprintf(s_status, sizeof(s_status), "Not saved: %s", project_error());
            return 0;
        }
        s_objects_dirty = 0;
        s_restart = 1;
    }
    if (s_font_dirty && s_font_loaded) {
        if (!project_font_save(dir, s_font, s_font_w, s_font_h)) {
            snprintf(s_status, sizeof(s_status), "Not saved: %s", project_error());
            return 0;
        }
        s_font_dirty = 0;
        s_restart = 1;
    }
    if (s_texts_dirty && s_texts_loaded) {
        if (!project_texts_save(dir, &s_texts)) {
            snprintf(s_status, sizeof(s_status), "Not saved: %s", project_error());
            return 0;
        }
        s_texts_dirty = 0;
        s_restart = 1;
    }
    s_dirty = 0;
    snprintf(s_status, sizeof(s_status), "Saved floor%02d.txt", s_number);
    return 1;
}

/* A camera's pictures and masks are named by its number: moving a file
 * from camera `from` to `to` (or into backgrounds/deleted/ when to is
 * -1), when it is there. */
static void move_camera_files(const char *dir, int floor, int from, int to)
{
    char old_path[1300], new_path[1300], name[64];
    int k;

    for (k = -2; k < PROJECT_MASKS; k++) {
        const char *suffix = k == -2 ? "" : k == -1 ? "_draft" : NULL;
        char tail[16];

        if (suffix == NULL) {
            snprintf(tail, sizeof(tail), "_m%d", k);
            suffix = tail;
        }
        snprintf(name, sizeof(name), "backgrounds/%02d_%02d%s.png", floor, from, suffix);
        snprintf(old_path, sizeof(old_path), "%s/%s", dir, name);
        if (to >= 0) {
            snprintf(new_path, sizeof(new_path), "%s/backgrounds/%02d_%02d%s.png", dir, floor, to,
                     suffix);
        } else {
            snprintf(new_path, sizeof(new_path), "%s/backgrounds/deleted", dir);
            platform_make_dir(new_path);
            snprintf(new_path, sizeof(new_path), "%s/backgrounds/deleted/%02d_%02d%s.png", dir,
                     floor, from, suffix);
        }
        rename(old_path, new_path);     /* nothing when the file is not there */
    }
}

int ed_floor_delete_camera(int c)
{
    const char *dir = project_dir();
    int n, i, k;

    if (s_floor == NULL || dir == NULL || c < 0 || c >= s_floor->camera_count
        || s_floor->camera_count <= 1) {
        return 0;
    }
    n = s_floor->camera_count;
    for (i = 0; i < n; i++) {           /* every mask in memory, before the numbers move */
        for (k = 0; k < s_floor->cameras[i].mask_count; k++) {
            ed_floor_mask(i, k);
        }
    }
    for (k = 0; k < PROJECT_MASKS; k++) {
        free(s_bits[c][k]);
    }
    memmove(&s_floor->cameras[c], &s_floor->cameras[c + 1],
            sizeof(s_floor->cameras[0]) * (size_t)(n - c - 1));
    memmove(&s_bits[c], &s_bits[c + 1], sizeof(s_bits[0]) * (size_t)(n - c - 1));
    memmove(&s_bits_dirty[c], &s_bits_dirty[c + 1], sizeof(s_bits_dirty[0]) * (size_t)(n - c - 1));
    memset(&s_bits[n - 1], 0, sizeof(s_bits[0]));
    memset(&s_bits_dirty[n - 1], 0, sizeof(s_bits_dirty[0]));
    s_floor->camera_count = n - 1;
    /* the files follow their cameras: the deleted one's are kept apart */
    move_camera_files(dir, s_number, c, -1);
    for (i = c + 1; i < n; i++) {
        move_camera_files(dir, s_number, i, i - 1);
    }
    s_dirty = 1;
    if (!ed_floor_save()) {
        return 0;
    }
    snprintf(s_status, sizeof(s_status), "Camera %d deleted and the floor saved; its pictures "
             "are in backgrounds/deleted", c);
    return 1;
}

void ed_floor_restart_next(void)
{
    s_restart = 1;
}

void ed_floor_build_and_play(void)
{
    if (!ed_floor_save()) {
        return;
    }
    if (!project_pack(project_dir())) {
        snprintf(s_status, sizeof(s_status), "Not built: %s", project_error());
        return;
    }
    if (s_restart) {
        snprintf(s_status, sizeof(s_status), "Built; the game starts again and plays (F5 stops)");
    } else {
        snprintf(s_status, sizeof(s_status), "Built; floor %d reloaded and playing (F5 stops)",
                 s_number);
    }
    ed_game_reload(s_restart);
    s_restart = 0;
}

void ed_floor_revert(void)
{
    load();
}

/* Save, Build and play, Revert, in a column from x, y; the y under them. */
s16 ed_floor_buttons(s16 x, s16 y)
{
    if (ed_button(x, y, "Save")) {
        ed_floor_save();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Build and play")) {
        ed_floor_build_and_play();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Revert")) {
        ed_floor_revert();
    }
    return (s16)(y + ed_widget_height() + 4);
}
