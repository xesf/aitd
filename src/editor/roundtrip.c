/*
 * roundtrip.c - the writers' check (--stage=roundtrip, part of make
 * check): every file of the title that a writer covers is read into the
 * writer's model, written back and compared with what was read.
 *
 *   containers   each entry, after a stored container is built from them
 *                and read back; the whole file too when it is all stored
 *   OBJETS.ITD, DEFINES.ITD, VARS.ITD
 *   text tables  every entry of the language's text container
 *   rooms        every room of every floor, and the floor blobs
 *   cameras      every camera of every floor, and the floor blobs
 *   life         every script of LISTLIFE.PAK, through its text
 *
 * It prints a line per kind and the first differences, and returns the
 * number of items that do not come back the same.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "pak.h"
#include "platform.h"
#include "subsystems.h"
#include "editor/writer.h"

struct tally {
    const char *kind;
    int ok, bad, shown;
};

/* Compares and counts; prints the first few differences of a kind. */
static void check(struct tally *t, const char *what, const u8 *want, u32 want_size,
                  const struct wbuf *got)
{
    u32 i;

    if (!got->failed && got->size == want_size
        && (want_size == 0 || memcmp(got->data, want, want_size) == 0)) {
        t->ok++;
        return;
    }
    t->bad++;
    if (t->shown++ >= 5) {
        return;
    }
    for (i = 0; i < want_size && i < got->size && got->data[i] == want[i]; i++) {
    }
    printf("  %s %s: %u bytes written for %u, first difference at %u\n", t->kind, what,
           (unsigned)got->size, (unsigned)want_size, (unsigned)i);
}

static void report(const struct tally *t)
{
    printf("roundtrip %-10s %5d ok %5d different\n", t->kind, t->ok, t->bad);
}

/* A whole file by name, through the data folder or the disc image. */
static u8 *file_bytes(const char *name, u32 *size)
{
    char path[1024];
    FILE *f;
    long n;
    u8 *data;

    if (!platform_resolve_path(name, path, sizeof(path)) || (f = fopen(path, "rb")) == NULL) {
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

/* Every entry of a container, decoded; NULL entries are empty. */
static int entries_of(const char *name, u8 ***out, u32 **sizes)
{
    struct pak pak;
    int n, i;

    if (!pak_open(&pak, name)) {
        return -1;
    }
    n = pak_entry_count(&pak);
    *out = calloc((size_t)n + 1, sizeof(**out));
    *sizes = calloc((size_t)n + 1, sizeof(**sizes));
    for (i = 0; i < n && *out != NULL && *sizes != NULL; i++) {
        (*out)[i] = pak_read_entry(&pak, i, &(*sizes)[i]);
        if ((*out)[i] == NULL) {
            (*sizes)[i] = 0;
        }
    }
    pak_close(&pak);
    return n;
}

static void entries_free(u8 **e, u32 *sizes, int n)
{
    int i;

    for (i = 0; i < n && e != NULL; i++) {
        mem_free(e[i]);
    }
    free(e);
    free(sizes);
}

static u32 rd32(const u8 *p, u32 at)
{
    return (u32)p[at] | ((u32)p[at + 1] << 8) | ((u32)p[at + 2] << 16) | ((u32)p[at + 3] << 24);
}

/* Reads entry i of a container built in memory, stored. */
static int built_entry(const struct wbuf *b, int i, const u8 **data, u32 *size)
{
    u32 at;

    if ((u32)(i + 2) * 4 > b->size) {
        return 0;
    }
    at = (u32)b->data[(i + 1) * 4] | ((u32)b->data[(i + 1) * 4 + 1] << 8)
       | ((u32)b->data[(i + 1) * 4 + 2] << 16) | ((u32)b->data[(i + 1) * 4 + 3] << 24);
    if (at + 16 > b->size) {
        return 0;
    }
    *size = (u32)b->data[at + 4] | ((u32)b->data[at + 5] << 8) | ((u32)b->data[at + 6] << 16)
          | ((u32)b->data[at + 7] << 24);
    *data = b->data + at + 16;
    return at + 16 + *size <= b->size;
}

static void containers(struct tally *t, const char *name)
{
    u8 **e = NULL, *file;
    u32 *sizes = NULL, file_size = 0;
    struct wr_entry *list;
    struct wbuf b, one;
    int n = entries_of(name, &e, &sizes), i, all_stored;

    if (n <= 0) {
        return;
    }
    list = calloc((size_t)n, sizeof(*list));
    for (i = 0; i < n && list != NULL; i++) {
        list[i].data = e[i];
        list[i].size = sizes[i];
    }
    /* what lies between an entry and the next, from the file */
    file = file_bytes(name, &file_size);
    for (i = 0; i < n && list != NULL && file != NULL; i++) {
        u32 at = rd32(file, (u32)(i + 1) * 4);
        u32 next = i + 1 < n ? rd32(file, (u32)(i + 2) * 4) : file_size;
        u32 end = at + 16 + rd32(file, at + 4) + file[at + 14];

        if (file[at + 12] == 0 && next > end && next <= file_size) {
            list[i].tail = file + end;
            list[i].tail_size = next - end;
        }
    }
    wb_init(&b);
    pak_build(&b, list, n);
    for (i = 0; i < n; i++) {
        const u8 *d = NULL;
        u32 s = 0;
        char what[64];

        wb_init(&one);
        if (built_entry(&b, i, &d, &s)) {
            wb_bytes(&one, d, s);
        } else {
            one.failed = 1;
        }
        snprintf(what, sizeof(what), "%s entry %d", name, i);
        check(t, what, e[i], sizes[i], &one);
        wb_free(&one);
    }
    /* A container whose entries are all stored comes back whole. */
    all_stored = file != NULL;
    for (i = 0; all_stored && i < n; i++) {
        const u8 *head = NULL;
        u32 s;

        if (!built_entry(&b, i, &head, &s)) {
            all_stored = 0;
            break;
        }
        {
            u32 at = (u32)file[(i + 1) * 4] | ((u32)file[(i + 1) * 4 + 1] << 8)
                   | ((u32)file[(i + 1) * 4 + 2] << 16) | ((u32)file[(i + 1) * 4 + 3] << 24);

            all_stored = at + 16 <= file_size && file[at + 12] == 0 && file[at + 13] == 0
                         && file[at + 14] == 0;
        }
    }
    if (all_stored) {
        char what[64];

        snprintf(what, sizeof(what), "%s whole", name);
        check(t, what, file, file_size, &b);
    }
    free(file);
    wb_free(&b);
    free(list);
    entries_free(e, sizes, n);
}

static void plain_files(struct tally *t)
{
    u32 size = 0;
    u8 *data;
    struct wbuf b;

    if ((data = file_bytes("OBJETS.ITD", &size)) != NULL) {
        struct world_object *objects = NULL;
        int n = objects_parse(data, size, &objects);

        wb_init(&b);
        if (n >= 0) {
            objects_build(&b, objects, n);
            mem_free(objects);
        } else {
            b.failed = 1;
        }
        check(t, "OBJETS.ITD", data, size, &b);
        wb_free(&b);
        free(data);
    }
    if ((data = file_bytes("DEFINES.ITD", &size)) != NULL) {
        u16 words[512];
        int n = (int)(size / 2), i;

        wb_init(&b);
        for (i = 0; i < n && i < 512; i++) {
            words[i] = (u16)((data[i * 2] << 8) | data[i * 2 + 1]);
        }
        defines_build(&b, words, n < 512 ? n : 512);
        check(t, "DEFINES.ITD", data, size, &b);
        wb_free(&b);
        free(data);
    }
    if ((data = file_bytes("VARS.ITD", &size)) != NULL) {
        s16 *words = malloc(size + 2);
        int n = (int)(size / 2), i;

        wb_init(&b);
        for (i = 0; i < n && words != NULL; i++) {
            words[i] = (s16)(data[i * 2] | (data[i * 2 + 1] << 8));
        }
        if (words != NULL) {
            vars_build(&b, words, n);
        }
        check(t, "VARS.ITD", data, size, &b);
        free(words);
        wb_free(&b);
        free(data);
    }
}

static void texts(struct tally *t)
{
    u8 **e = NULL;
    u32 *sizes = NULL;
    int n = entries_of(text_pak_name(), &e, &sizes), i;

    for (i = 0; i < n; i++) {
        struct wr_text_table table;
        struct wbuf b;
        char what[64];

        wb_init(&b);
        if (e[i] != NULL && text_parse(e[i], sizes[i], &table)) {
            text_build(&b, &table);
            text_table_release(&table);
        } else if (sizes[i] > 0) {
            b.failed = 1;
        }
        snprintf(what, sizeof(what), "%s entry %d", text_pak_name(), i);
        check(t, what, e[i], sizes[i], &b);
        wb_free(&b);
    }
    entries_free(e, sizes, n);
}

static void one_room(struct tally *t, const char *what, const u8 *data, u32 size)
{
    struct wr_room room;
    struct wbuf b;

    wb_init(&b);
    if (room_parse(data, size, &room)) {
        room_build(&b, &room);
        room_free(&room);
    } else {
        b.failed = 1;
    }
    check(t, what, data, size, &b);
    wb_free(&b);
}

static void one_camera(struct tally *t, const char *what, const u8 *data, u32 size)
{
    static struct wr_camera cam;
    struct wbuf b;
    int view_size = game_current()->camera_view_size;

    wb_init(&b);
    if (camera_parse(data, size, view_size, &cam)) {
        camera_build(&b, &cam, view_size);
        camera_free(&cam);
    } else {
        b.failed = 1;
    }
    check(t, what, data, size, &b);
    wb_free(&b);
}

/* Each record of a floor blob, then the blob built from the records. */
static void blob(struct tally *records, struct tally *blobs, const char *name, const u8 *data,
                 u32 size, int rooms)
{
    static struct wr_entry list[1024];
    struct wr_blob_extra extra;
    int n = blob_split(data, size, list, 1024, &extra), i;
    struct wbuf b;
    char what[64];

    for (i = 0; i < n; i++) {
        snprintf(what, sizeof(what), "%s record %d", name, i);
        if (rooms) {
            one_room(records, what, list[i].data, list[i].size);
        } else {
            one_camera(records, what, list[i].data, list[i].size);
        }
    }
    wb_init(&b);
    if (n >= 0) {
        blob_build(&b, list, n, &extra);
    } else {
        b.failed = 1;
    }
    check(blobs, name, data, size, &b);
    wb_free(&b);
}

static void floors(struct tally *rooms, struct tally *cameras, struct tally *blobs)
{
    const struct game_profile *p = game_current();
    int floor;

    for (floor = 0; floor < 100; floor++) {
        char room_name[32], camera_name[32], what[64];
        u8 **e = NULL, **c = NULL;
        u32 *es = NULL, *cs = NULL;
        int n, m, i;

        snprintf(room_name, sizeof(room_name), "%s%02d.PAK", p->room_prefix, floor);
        n = entries_of(room_name, &e, &es);
        if (n <= 0) {
            continue;
        }
        if (p->floor_layout == FLOOR_ETAGE_BLOB) {
            snprintf(what, sizeof(what), "%s rooms", room_name);
            blob(rooms, blobs, what, e[0], es[0], 1);
            if (n > 1) {
                snprintf(what, sizeof(what), "%s cameras", room_name);
                blob(cameras, blobs, what, e[1], es[1], 0);
            }
        } else {
            for (i = 0; i < n; i++) {
                snprintf(what, sizeof(what), "%s entry %d", room_name, i);
                one_room(rooms, what, e[i], es[i]);
            }
            snprintf(camera_name, sizeof(camera_name), "%s%02d.PAK", p->camera_prefix, floor);
            m = entries_of(camera_name, &c, &cs);
            for (i = 0; i < m; i++) {
                snprintf(what, sizeof(what), "%s entry %d", camera_name, i);
                one_camera(cameras, what, c[i], cs[i]);
            }
            entries_free(c, cs, m);
        }
        entries_free(e, es, n);
    }
}

static int s_raw_scripts;       /* scripts listed in part as WORDS */
static int s_raw_tracks;

static void tracks(struct tally *t)
{
    u8 **e = NULL;
    u32 *sizes = NULL;
    int n = entries_of("LISTTRAK.PAK", &e, &sizes), i;

    for (i = 0; i < n; i++) {
        char *text = e[i] != NULL ? track_disassemble(e[i], sizes[i]) : NULL;
        char what[64], error[128];
        struct wbuf b;

        wb_init(&b);
        /* words after the last END or REWIND are leftovers nothing reads;
         * anywhere else they would be commands not understood */
        if (text != NULL && strstr(text, "WORDS") != NULL
            && strstr(text, "END\nWORDS") == NULL && strstr(text, "REWIND\nWORDS") == NULL) {
            s_raw_tracks++;
            if (getenv("AITD_TRACE") != NULL) {
                printf("  track %d listed in part as WORDS\n", i);
            }
        }
        if (text != NULL) {
            if (!track_assemble(text, &b, error, sizeof(error))) {
                printf("  track %d: %s\n", i, error);
                b.failed = 1;
            }
        } else if (sizes[i] > 0) {
            b.failed = 1;
        }
        snprintf(what, sizeof(what), "LISTTRAK entry %d", i);
        check(t, what, e[i], sizes[i], &b);
        free(text);
        wb_free(&b);
    }
    entries_free(e, sizes, n);
}

static void life(struct tally *t)
{
    u8 **e = NULL;
    u32 *sizes = NULL;
    int n = entries_of("LISTLIFE.PAK", &e, &sizes), i;

    for (i = 0; i < n; i++) {
        char *text = e[i] != NULL ? life_disassemble(e[i], sizes[i]) : NULL;
        char what[64], error[128];
        struct wbuf b;

        wb_init(&b);
        if (text != NULL && (strncmp(text, "WORDS", 5) == 0 || strstr(text, "\nWORDS") != NULL)) {
            s_raw_scripts++;
            if (getenv("AITD_TRACE") != NULL) {
                printf("  life %d listed in part as WORDS\n", i);
            }
        }
        if (text != NULL) {
            if (!life_assemble(text, &b, error, sizeof(error))) {
                printf("  life %d: %s\n", i, error);
                b.failed = 1;
            }
        } else if (sizes[i] > 0) {
            b.failed = 1;
        }
        snprintf(what, sizeof(what), "LISTLIFE entry %d", i);
        check(t, what, e[i], sizes[i], &b);
        free(text);
        wb_free(&b);
    }
    entries_free(e, sizes, n);
}

int roundtrip_check(void)
{
    static const char *const paks[] = {
        "LISTLIFE.PAK", "LISTTRAK.PAK", "LISTBODY.PAK", "LISTANIM.PAK", "ITD_RESS.PAK"
    };
    struct tally pak = { "containers", 0, 0, 0 }, plain = { "files", 0, 0, 0 };
    struct tally text = { "texts", 0, 0, 0 }, rooms = { "rooms", 0, 0, 0 };
    struct tally cameras = { "cameras", 0, 0, 0 }, blobs = { "blobs", 0, 0, 0 };
    struct tally scripts = { "life", 0, 0, 0 }, trak = { "tracks", 0, 0, 0 };
    size_t i;

    printf("roundtrip: %s\n", game_current()->name);
    for (i = 0; i < sizeof(paks) / sizeof(paks[0]); i++) {
        containers(&pak, paks[i]);
    }
    containers(&pak, text_pak_name());
    plain_files(&plain);
    texts(&text);
    floors(&rooms, &cameras, &blobs);
    life(&scripts);
    tracks(&trak);

    report(&pak);
    report(&plain);
    report(&text);
    report(&rooms);
    report(&cameras);
    report(&blobs);
    report(&scripts);
    report(&trak);
    printf("roundtrip life scripts listed in part as WORDS: %d\n", s_raw_scripts);
    printf("roundtrip tracks with words not understood before their end: %d\n", s_raw_tracks);
    return pak.bad + plain.bad + text.bad + rooms.bad + cameras.bad + blobs.bad + scripts.bad
         + trak.bad;
}
