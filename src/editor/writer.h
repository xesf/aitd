/*
 * writer.h - the writers: each data format the editor can change, built
 * back into the bytes the engine reads.
 *
 * Every writer builds its output from a model of the data, not by copying
 * the original, so a project can make new data with it. The round-trip
 * check (roundtrip.c, --stage=roundtrip, part of make check) reads every
 * shipped file of a title into the model, writes it back and compares the
 * bytes; a writer is fit to save only while that holds for every title.
 * Fields whose meaning is not known yet are kept as they were read.
 */

#ifndef AITD_WRITER_H
#define AITD_WRITER_H

#include <stddef.h>

#include "aitd.h"
#include "world.h"

/* ---- a growing byte buffer (wr_core.c) ---------------------------------- */

struct wbuf {
    u8 *data;
    size_t size, capacity;
    int failed;                 /* an allocation failed; data is incomplete */
};

void wb_init(struct wbuf *b);
void wb_free(struct wbuf *b);
void wb_bytes(struct wbuf *b, const void *data, size_t size);
void wb_u8(struct wbuf *b, u8 v);
void wb_u16(struct wbuf *b, u16 v);         /* little endian */
void wb_u16_be(struct wbuf *b, u16 v);
void wb_u32(struct wbuf *b, u32 v);
/* Overwrites a word already written, at a byte offset. */
void wb_set_u16(struct wbuf *b, size_t at, u16 v);
void wb_set_u32(struct wbuf *b, size_t at, u32 v);

/* ---- PAK containers (wr_core.c) ----------------------------------------- */

struct wr_entry {
    const u8 *data;
    u32 size;
    const u8 *tail;             /* bytes after the entry that nothing reads */
    u32 tail_size;              /* (LISTTRAK.PAK has 16 after each); 0 none */
};

/* A container of `count` entries, all stored (method 0). The engine reads
 * it as it reads the shipped ones (pak.c). An empty entry is kept as an
 * entry of size 0. */
void pak_build(struct wbuf *out, const struct wr_entry *entries, int count);

/* ---- the edits folder (wr_core.c) --------------------------------------- */

/* Where saved files go: platform_edit_dir. The engine looks there before
 * the data folder, so a saved file replaces the shipped one. */
const char *edit_dir(void);
/* Writes a file into the edits folder; 1 when it is all written. */
int edit_save(const char *name, const u8 *data, size_t size);

/* ---- objects and variables (wr_world.c) --------------------------------- */

/* OBJETS.ITD: a u16 count, then a record per object, 54 bytes, or 52 in
 * Alone in the Dark 1, which has no mark (game profile object_size). */
void objects_build(struct wbuf *out, const struct world_object *objects, int count);
/* Reads OBJETS.ITD's bytes into a new array (mem_free it); -1 when the
 * size is wrong. */
int objects_parse(const u8 *data, u32 size, struct world_object **out);

/* DEFINES.ITD: big endian words. VARS.ITD: little endian words. */
void defines_build(struct wbuf *out, const u16 *words, int count);
void vars_build(struct wbuf *out, const s16 *words, int count);

/* ---- floors (wr_world.c) ------------------------------------------------ */

/* A collision box or a scene zone: the box in room coordinates, a
 * parameter and a type (world.h). */
struct wr_box {
    s16 zv[6];
    s16 param, type;
};

struct wr_room {
    s16 x, y, z;                /* tenths */
    int camera_count;
    s16 cameras[64];
    int hardcol_count, zone_count;
    struct wr_box *hardcol, *zones;
};

/* A room record from its bytes; 0 when it is not one. Free with
 * room_free. */
int room_parse(const u8 *data, u32 size, struct wr_room *out);
void room_free(struct wr_room *room);
void room_build(struct wbuf *out, const struct wr_room *room);

/* A camera record: its head, a view per room it shows, and the lists the
 * views point at (zones, masks, rectangles; docs/formats.md). The lists
 * are kept as the bytes they span, each once however many views share
 * it, in the order they lie in; their contents are not modelled yet. */
struct wr_camera_view {
    s16 room;
    int list[4];                /* list numbers: masks, zones, animations,
                                   rectangles; AITD1 has two (cover list,
                                   zones). -1: `raw` is kept as it was */
    u16 raw[4];
    u8 rest[16];                /* what follows the offsets (Time Gate's
                                   light), kept as read */
};

struct wr_camera {
    s16 head[9];                /* alpha beta gamma, x y z, z offset, focal x y */
    int view_count;
    struct wr_camera_view views[64];
    int list_count;
    u8 *lists[256];             /* each list's bytes */
    u32 list_size[256];
};

int camera_parse(const u8 *data, u32 size, int view_size, struct wr_camera *out);
void camera_free(struct wr_camera *cam);
void camera_build(struct wbuf *out, const struct wr_camera *cam, int view_size);

/* A floor blob (Alone in the Dark 1, 2, Jack): u32 offsets, then records.
 * Alone in the Dark 1's tables have slots past the last record that hold
 * leftovers; `extra` keeps them. */
struct wr_blob_extra {
    int count;
    u32 slots[64];
};
void blob_build(struct wbuf *out, const struct wr_entry *records, int count,
                const struct wr_blob_extra *extra);
/* Splits a blob into its records; the count, or -1. Records point into it. */
int blob_split(const u8 *data, u32 size, struct wr_entry *out, int max,
               struct wr_blob_extra *extra);

/* ---- text tables (wr_text.c) -------------------------------------------- */

/* A text container entry: lines of @id:text. Whatever lies between the
 * records (line ends, stray bytes) is kept with the record it follows. */
struct wr_text_record {
    int id;
    char *text;                 /* the record's text, without its line end */
    char *after;                /* the bytes up to the next record */
};

struct wr_text_table {
    char *before;               /* the bytes before the first record */
    int count;
    struct wr_text_record *records;
};

int text_parse(const u8 *data, u32 size, struct wr_text_table *out);
void text_build(struct wbuf *out, const struct wr_text_table *table);
void text_table_release(struct wr_text_table *table);

/* ---- life scripts (life_text.c) ------------------------------------------ */

/* A script as text, one instruction a line, in the game's own opcode and
 * variable names (docs/scripting.md). An IF whose jump fits is a block,
 * IF ... ELSE ... ENDIF; other jumps go to labels. Every word of the
 * script is in it: life_assemble gives back the same bytes. The text is
 * malloc'd. */
char *life_disassemble(const u8 *script, u32 size);
/* The same, and the word each line starts at (-1 for a label, an ENDIF
 * and the like), malloc'd in *line_at. */
char *life_disassemble_lines(const u8 *script, u32 size, int **line_at, int *lines);
/* With a function given, a variable shows its value (V3=5): a viewer's
 * text, which does not assemble. NULL goes back. */
void life_text_values(s16 (*value)(int var));
/* Builds a script from that text. Returns 0, with the line and the reason
 * in `error`, when it cannot. */
int life_assemble(const char *text, struct wbuf *out, char *error, size_t error_size);

/* ---- tracks (track_text.c) ----------------------------------------------- */

/* A track as text, one command a line (GOTO <room> <x> <z>, END, ...);
 * every word is in it: track_assemble gives back the same bytes. */
char *track_disassemble(const u8 *track, u32 size);
int track_assemble(const char *text, struct wbuf *out, char *error, size_t error_size);

/* ---- the check (roundtrip.c) ------------------------------------------- */

/* Reads, writes back and compares every file of the title in play that a
 * writer covers; the number that differ. */
int roundtrip_check(void);

#endif /* AITD_WRITER_H */
