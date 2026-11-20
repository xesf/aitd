/*
 * wr_world.c - the writers of the world's data: OBJETS.ITD, DEFINES.ITD,
 * VARS.ITD, and the floors' rooms and cameras (docs/formats.md, "Floors
 * and rooms" and "Objects and variables").
 */

#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "world.h"
#include "editor/writer.h"

static s16 rd16(const u8 *p, u32 at)
{
    return (s16)(p[at] | (p[at + 1] << 8));
}

/* ---- objects and variables --------------------------------------------- */

/* The record's words in file order; Alone in the Dark 1 stops before mark. */
static int object_words(void)
{
    return game_current()->object_size / 2;
}

void objects_build(struct wbuf *out, const struct world_object *objects, int count)
{
    int i, k, n = object_words();

    wb_u16(out, (u16)count);
    for (i = 0; i < count; i++) {
        const s16 *w = (const s16 *)&objects[i];

        for (k = 0; k < n; k++) {
            wb_u16(out, (u16)w[k]);
        }
    }
}

int objects_parse(const u8 *data, u32 size, struct world_object **out)
{
    int count, i, k, n = object_words();

    if (size < 2) {
        return -1;
    }
    count = (u16)rd16(data, 0);
    if (size != 2 + (u32)count * (u32)n * 2) {
        return -1;
    }
    *out = mem_alloc(sizeof(**out) * (size_t)(count > 0 ? count : 1));
    if (*out == NULL) {
        return -1;
    }
    for (i = 0; i < count; i++) {
        s16 *w = (s16 *)&(*out)[i];

        memset(w, 0, sizeof(**out));
        (*out)[i].mark = -1;
        for (k = 0; k < n; k++) {
            w[k] = rd16(data, 2 + (u32)(i * n + k) * 2);
        }
    }
    return count;
}

void defines_build(struct wbuf *out, const u16 *words, int count)
{
    int i;

    for (i = 0; i < count; i++) {
        wb_u16_be(out, words[i]);
    }
}

void vars_build(struct wbuf *out, const s16 *words, int count)
{
    int i;

    for (i = 0; i < count; i++) {
        wb_u16(out, (u16)words[i]);
    }
}

/* ---- rooms --------------------------------------------------------------- */

/* A box list: a u16 count, then 16 bytes a box. */
static int boxes_parse(const u8 *data, u32 size, u32 at, struct wr_box **out, int *count)
{
    int n, i, k;

    if (at + 2 > size) {
        return 0;
    }
    n = (u16)rd16(data, at);
    if (at + 2 + (u32)n * 16 > size) {
        return 0;
    }
    *out = calloc((size_t)(n > 0 ? n : 1), sizeof(**out));
    if (*out == NULL) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        u32 p = at + 2 + (u32)i * 16;

        for (k = 0; k < 6; k++) {
            (*out)[i].zv[k] = rd16(data, p + (u32)k * 2);
        }
        (*out)[i].param = rd16(data, p + 12);
        (*out)[i].type = rd16(data, p + 14);
    }
    *count = n;
    return 1;
}

static void boxes_build(struct wbuf *out, const struct wr_box *boxes, int count)
{
    int i, k;

    wb_u16(out, (u16)count);
    for (i = 0; i < count; i++) {
        for (k = 0; k < 6; k++) {
            wb_u16(out, (u16)boxes[i].zv[k]);
        }
        wb_u16(out, (u16)boxes[i].param);
        wb_u16(out, (u16)boxes[i].type);
    }
}

int room_parse(const u8 *data, u32 size, struct wr_room *out)
{
    int i;

    memset(out, 0, sizeof(*out));
    if (size < 12) {
        return 0;
    }
    out->x = rd16(data, 4);
    out->y = rd16(data, 6);
    out->z = rd16(data, 8);
    out->camera_count = (u16)rd16(data, 10);
    if (out->camera_count > 64 || 12 + (u32)out->camera_count * 2 > size) {
        return 0;
    }
    for (i = 0; i < out->camera_count; i++) {
        out->cameras[i] = rd16(data, 12 + (u32)i * 2);
    }
    if (!boxes_parse(data, size, (u16)rd16(data, 0), &out->hardcol, &out->hardcol_count)
        || !boxes_parse(data, size, (u16)rd16(data, 2), &out->zones, &out->zone_count)) {
        room_free(out);
        return 0;
    }
    return 1;
}

void room_free(struct wr_room *room)
{
    free(room->hardcol);
    free(room->zones);
    room->hardcol = room->zones = NULL;
}

/* The head, the cameras, the collision boxes, then the scene zones. */
void room_build(struct wbuf *out, const struct wr_room *room)
{
    size_t start = out->size;
    int i;

    wb_u16(out, 0);
    wb_u16(out, 0);
    wb_u16(out, (u16)room->x);
    wb_u16(out, (u16)room->y);
    wb_u16(out, (u16)room->z);
    wb_u16(out, (u16)room->camera_count);
    for (i = 0; i < room->camera_count; i++) {
        wb_u16(out, (u16)room->cameras[i]);
    }
    wb_set_u16(out, start, (u16)(out->size - start));
    boxes_build(out, room->hardcol, room->hardcol_count);
    wb_set_u16(out, start + 2, (u16)(out->size - start));
    boxes_build(out, room->zones, room->zone_count);
}

/* ---- cameras ------------------------------------------------------------- */

static int offset_count(void)
{
    return game_current()->life_dialect == LIFE_DIALECT_AITD1 ? 2 : 4;
}

int camera_parse(const u8 *data, u32 size, int view_size, struct wr_camera *out)
{
    u32 starts[256 + 1], views_end;
    int n = offset_count(), i, k, s, count = 0;

    memset(out, 0, sizeof(*out));
    if (size < 20) {
        return 0;
    }
    for (i = 0; i < 9; i++) {
        out->head[i] = rd16(data, (u32)i * 2);
    }
    out->view_count = (u16)rd16(data, 18);
    views_end = 20 + (u32)out->view_count * (u32)view_size;
    if (out->view_count > 64 || views_end > size || 2 + 2 * n > view_size
        || view_size - 2 - 2 * n > (int)sizeof(out->views[0].rest)) {
        return 0;
    }

    /* The lists start at every distinct offset the views hold; the first
     * starts where the views end, and each runs to the next. */
    starts[count++] = views_end;
    for (i = 0; i < out->view_count; i++) {
        const u8 *v = data + 20 + i * view_size;

        out->views[i].room = rd16(v, 0);
        for (k = 0; k < n; k++) {
            u32 off = (u16)rd16(v, 2 + (u32)k * 2);

            out->views[i].raw[k] = (u16)off;
            if (off < views_end || off >= size) {
                continue;
            }
            for (s = 0; s < count && starts[s] != off; s++) {
            }
            if (s == count && count < 256) {
                starts[count++] = off;
            }
        }
        memcpy(out->views[i].rest, v + 2 + 2 * n, (size_t)(view_size - 2 - 2 * n));
    }
    /* in the order they lie in */
    for (i = 1; i < count; i++) {
        for (k = i; k > 0 && starts[k - 1] > starts[k]; k--) {
            u32 t = starts[k];

            starts[k] = starts[k - 1];
            starts[k - 1] = t;
        }
    }
    for (i = 0; i < count; i++) {
        u32 end = i + 1 < count ? starts[i + 1] : size;

        out->list_size[i] = end - starts[i];
        out->lists[i] = malloc(out->list_size[i] > 0 ? out->list_size[i] : 1);
        if (out->lists[i] == NULL) {
            camera_free(out);
            return 0;
        }
        memcpy(out->lists[i], data + starts[i], out->list_size[i]);
    }
    out->list_count = count;
    for (i = 0; i < out->view_count; i++) {
        for (k = 0; k < 4; k++) {
            out->views[i].list[k] = -1;
            for (s = 0; k < n && s < count; s++) {
                if (starts[s] == out->views[i].raw[k] && out->views[i].raw[k] >= views_end) {
                    out->views[i].list[k] = s;
                }
            }
        }
    }
    return 1;
}

void camera_free(struct wr_camera *cam)
{
    int i;

    for (i = 0; i < cam->list_count; i++) {
        free(cam->lists[i]);
        cam->lists[i] = NULL;
    }
    cam->list_count = 0;
}

void camera_build(struct wbuf *out, const struct wr_camera *cam, int view_size)
{
    size_t start = out->size;
    u32 at[256];
    int n = offset_count(), i, k;

    at[0] = 20 + (u32)cam->view_count * (u32)view_size;
    for (i = 1; i < cam->list_count; i++) {
        at[i] = at[i - 1] + cam->list_size[i - 1];
    }
    for (i = 0; i < 9; i++) {
        wb_u16(out, (u16)cam->head[i]);
    }
    wb_u16(out, (u16)cam->view_count);
    for (i = 0; i < cam->view_count; i++) {
        const struct wr_camera_view *v = &cam->views[i];

        wb_u16(out, (u16)v->room);
        for (k = 0; k < n; k++) {
            wb_u16(out, v->list[k] >= 0 ? (u16)at[v->list[k]] : v->raw[k]);
        }
        wb_bytes(out, v->rest, (size_t)(view_size - 2 - 2 * n));
    }
    for (i = 0; i < cam->list_count; i++) {
        wb_bytes(out, cam->lists[i], cam->list_size[i]);
    }
    (void)start;
}

/* ---- floor blobs --------------------------------------------------------- */

void blob_build(struct wbuf *out, const struct wr_entry *records, int count,
                const struct wr_blob_extra *extra)
{
    int slots = extra != NULL ? extra->count : 0;
    u32 at = (u32)(count + slots) * 4;
    int i;

    for (i = 0; i < count; i++) {
        wb_u32(out, at);
        at += records[i].size;
    }
    for (i = 0; i < slots; i++) {
        wb_u32(out, extra->slots[i]);
    }
    for (i = 0; i < count; i++) {
        wb_bytes(out, records[i].data, records[i].size);
    }
}

static u32 rd32(const u8 *p, u32 at)
{
    return (u32)p[at] | ((u32)p[at + 1] << 8) | ((u32)p[at + 2] << 16) | ((u32)p[at + 3] << 24);
}

int blob_split(const u8 *data, u32 size, struct wr_entry *out, int max,
               struct wr_blob_extra *extra)
{
    u32 first, last = 0, offsets[1024];
    int count = 0, i;

    if (size < 4) {
        return -1;
    }
    first = (u32)data[0] | ((u32)data[1] << 8) | ((u32)data[2] << 16) | ((u32)data[3] << 24);
    while (count < (int)(first / 4) && count < max && count < 1024) {
        u32 off = (u32)data[count * 4] | ((u32)data[count * 4 + 1] << 8)
                | ((u32)data[count * 4 + 2] << 16) | ((u32)data[count * 4 + 3] << 24);

        if (off >= size || off <= last) {
            break;
        }
        offsets[count++] = off;
        last = off;
    }
    memset(out, 0, sizeof(*out) * (size_t)count);
    for (i = 0; i < count; i++) {
        out[i].data = data + offsets[i];
        out[i].size = (i + 1 < count ? offsets[i + 1] : size) - offsets[i];
    }
    /* the table runs to the first record; what lies past the last offset */
    extra->count = 0;
    for (i = count; i < (int)(first / 4) && extra->count < 64 && (u32)i * 4 + 4 <= size; i++) {
        extra->slots[extra->count++] = rd32(data, (u32)i * 4);
    }
    return count;
}
