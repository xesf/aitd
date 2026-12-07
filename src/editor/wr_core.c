/*
 * wr_core.c - what every writer uses: a growing byte buffer, the PAK
 * container, and the edits folder that saved files go to.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "platform.h"
#include "pak.h"
#include "editor/writer.h"

void wb_init(struct wbuf *b)
{
    memset(b, 0, sizeof(*b));
}

void wb_free(struct wbuf *b)
{
    free(b->data);
    wb_init(b);
}

void wb_bytes(struct wbuf *b, const void *data, size_t size)
{
    if (b->failed || size == 0) {
        return;
    }
    if (b->size + size > b->capacity) {
        size_t grown = b->capacity < 256 ? 256 : b->capacity;
        u8 *bigger;

        while (grown < b->size + size) {
            grown *= 2;
        }
        bigger = realloc(b->data, grown);
        if (bigger == NULL) {
            b->failed = 1;
            return;
        }
        b->data = bigger;
        b->capacity = grown;
    }
    memcpy(b->data + b->size, data, size);
    b->size += size;
}

void wb_u8(struct wbuf *b, u8 v)
{
    wb_bytes(b, &v, 1);
}

void wb_u16(struct wbuf *b, u16 v)
{
    u8 p[2];

    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    wb_bytes(b, p, 2);
}

void wb_u16_be(struct wbuf *b, u16 v)
{
    u8 p[2];

    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
    wb_bytes(b, p, 2);
}

void wb_u32(struct wbuf *b, u32 v)
{
    u8 p[4];

    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
    wb_bytes(b, p, 4);
}

void wb_set_u16(struct wbuf *b, size_t at, u16 v)
{
    if (!b->failed && at + 2 <= b->size) {
        b->data[at] = (u8)v;
        b->data[at + 1] = (u8)(v >> 8);
    }
}

void wb_set_u32(struct wbuf *b, size_t at, u32 v)
{
    if (!b->failed && at + 4 <= b->size) {
        b->data[at] = (u8)v;
        b->data[at + 1] = (u8)(v >> 8);
        b->data[at + 2] = (u8)(v >> 16);
        b->data[at + 3] = (u8)(v >> 24);
    }
}

/* The directory is u32 offsets: slot 0, which is 0, then one per entry
 * (pak_open). It has no end mark of its own: the first entry's reserved
 * word, 0, ends it, as in the shipped files. Each entry is a 16 byte head
 * (reserved, packed size, unpacked size, method 0, flags, skip, unused)
 * and its bytes. */
void pak_build(struct wbuf *out, const struct wr_entry *entries, int count)
{
    u32 at = (u32)(count + 1) * 4;
    int i;

    wb_u32(out, 0);
    for (i = 0; i < count; i++) {
        wb_u32(out, at);
        at += 16 + entries[i].size + entries[i].tail_size;
    }
    for (i = 0; i < count; i++) {
        wb_u32(out, 0);
        wb_u32(out, entries[i].size);
        wb_u32(out, entries[i].size);
        wb_u32(out, 0);             /* method 0, no flags, no skip */
        wb_bytes(out, entries[i].data, entries[i].size);
        wb_bytes(out, entries[i].tail, entries[i].tail_size);
    }
}

const char *edit_dir(void)
{
    return platform_edit_dir();
}

int edit_save(const char *name, const u8 *data, size_t size)
{
    char path[1100];
    FILE *f;
    size_t written;

    pak_cache_flush();          /* the saved file is read first from now on */
    platform_make_dir(edit_dir());
    snprintf(path, sizeof(path), "%s/%s", edit_dir(), name);
    f = fopen(path, "wb");
    if (f == NULL) {
        return 0;
    }
    written = fwrite(data, 1, size, f);
    return fclose(f) == 0 && written == size;
}
