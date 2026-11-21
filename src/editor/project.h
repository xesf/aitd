/*
 * project.h - a game made with the engine (project.c): its sources, a new
 * one from the starter kit, and the data the engine reads built from them.
 */

#ifndef AITD_PROJECT_H
#define AITD_PROJECT_H

#include <stddef.h>

#include "aitd.h"
#include "editor/writer.h"

enum { PROJECT_ROOMS = 64, PROJECT_CAMERAS = 64, PROJECT_BOXES = 256, PROJECT_MASKS = 16 };

/* A floor of a project, as floorNN.txt has it. A room's hardcol and zones
 * point into `boxes` and `zones`. */
struct project_floor {
    struct wr_room rooms[PROJECT_ROOMS];
    struct wr_box boxes[PROJECT_ROOMS][PROJECT_BOXES], zones[PROJECT_ROOMS][PROJECT_BOXES];
    int room_count;
    struct {
        s16 head[9];            /* alpha beta gamma, x y z, z offset, focal x y */
        int views[PROJECT_ROOMS], view_count;
        /* per view, where the player has to be for this camera to show
         * the room: x1 z1 x2 z2 in the room's units; the whole room when
         * has_zone is 0 */
        s16 zone[PROJECT_ROOMS][4];
        int has_zone[PROJECT_ROOMS];
        /* painted masks: the room, and the zone (x1 z1 x2 z2, the room's
         * units) where an actor is behind what the mask covers; the
         * pixels are backgrounds/NN_MM_mK.png */
        struct {
            int room;
            s16 zone[4];
        } masks[PROJECT_MASKS];
        int mask_count;
    } cameras[PROJECT_CAMERAS];
    int camera_count;
};

/* Reads and writes floorNN.txt. Writing replaces the file, its comments
 * with it. 0, with project_error, on failure. */
int project_floor_load(const char *dir, int floor, struct project_floor *f);
int project_floor_save(const char *dir, int floor, const struct project_floor *f);

/* The background camera c of the floor gets, 320 x 200, and its palette
 * (6 bit): the project's picture backgrounds/NN_MM.png when it has one
 * and `draft` is 0, else the rooms it shows drawn from their boxes.
 * Returns 1 for a picture, 0 for the drawing, -1 when the picture does
 * not read (project_error; the drawing is returned). */
int project_preview(const char *dir, int floor, const struct project_floor *f, int c,
                    u8 *pixels, u8 *palette, int draft);

/* Mask k of camera c of the floor: 64000 bytes, 1 where it covers, read
 * from backgrounds/NN_MM_mK.png (none: all 0, and 0 returned; -1 when it
 * does not read, project_error). Writing replaces the file. */
int project_mask_load(const char *dir, int floor, int c, int k, u8 *bits);
int project_mask_save(const char *dir, int floor, int c, int k, const u8 *bits);
void project_mask_name(char *out, size_t size, int floor, int c, int k);
/* 1 where collision box `box` of `room` shows in camera c's picture;
 * returns 0 when it does not show at all. */
int project_box_pixels(const struct project_floor *f, int c, int room, int box, u8 *bits);

/* Writes the drawing as backgrounds/NN_MM_draft.png, to paint over. */
int project_export_draft(const char *dir, int floor, const struct project_floor *f, int c);

/* Adds a room beside room `from`, the same size, with four walls: side 0
 * past its largest x, 1 past its smallest x, 2 past its largest z, 3 past
 * its smallest z. Its wall on that side lies on the room's own wall, a
 * door goes through both, a room link zone on each side of the door leads
 * to the other room, and a new camera shows the new room. Returns the new
 * room, or -1 (project_error). */
int project_room_add(struct project_floor *f, int from, int side);

/* The bounds of a room's collision boxes: x1 x2 z1 z2. */
void project_room_bounds(const struct wr_room *room, s16 *out);

/* objects.txt: the objects, OBJETS.ITD's records; the names of its
 * fields; a record with every field at its default. Loading returns the
 * count, or -1 (project_error). Saving writes only fields that differ
 * from their defaults. */
extern const char *const g_project_object_fields[27];
void project_object_default(struct world_object *o);
int project_objects_load(const char *dir, struct world_object *objects, int max);
int project_objects_save(const char *dir, const struct world_object *objects, int count);

/* font.png, the project's font: glyphs of up to PROJECT_GLYPH pixels a
 * side for characters 32 to 255, a byte a pixel (cells, glyph after
 * glyph). Loading gives the kit's 8 x 8 font, and 0, when the project
 * has none; -1 when it does not read. */
enum { PROJECT_GLYPH = 16 };
int project_font_load(const char *dir, u8 *cells, int *cw, int *ch);
int project_font_save(const char *dir, const u8 *cells, int cw, int ch);

/* A WAVE file: PCM, 8 or 16 bit, mono or stereo. 0, with the reason in
 * `why`, when it is not one the pack step takes. project_wav_mono8 makes
 * it mono 8 bit unsigned, as a WAVE file in `out` and, when pcm is not
 * NULL, as samples (malloc'd) with their count and rate. */
struct project_wav {
    int format, channels, bits;
    u32 rate, frames;
    const u8 *data;
    u32 data_size;
    char why[80];
};
int project_wav_info(const u8 *wav, u32 size, struct project_wav *info);
int project_wav_mono8(const u8 *wav, u32 size, struct wbuf *out, u8 **pcm, u32 *frames,
                      u32 *rate);

/* A static body from an OBJ file of the project (bodies/NNN.obj). */
int project_obj_body(const char *dir, const char *name, struct wbuf *out);

/* texts.txt, as a text table (writer.h). */
int project_texts_load(const char *dir, struct wr_text_table *table);
int project_texts_save(const char *dir, const struct wr_text_table *table);

/* The same from a project's own project.ini. */
int project_settings_of(const char *dir, char *name, size_t name_size, int *start_floor,
                        int *start_room);

/* Checks a project's sources (project_check.c): every problem goes to
 * `report`, an error or a warning, with where it is. Returns the number
 * of errors; *warnings gets the warnings. */
int project_check(const char *dir, void (*report)(int error, const char *where, const char *what,
                                                  void *user),
                  void *user, int *warnings);

/* The project the data folder was built from (project_dir= in
 * PROJECT.INI, which the pack step writes), or NULL. */
const char *project_dir(void);

/* Makes a project in `dir` from the starter kit: one floor, one room, one
 * camera and a player who walks. 0, with project_error, on failure. */
int project_new(const char *dir);

/* Builds the engine's files into dir/build. 0, with project_error, on
 * failure. */
int project_pack(const char *dir);

const char *project_error(void);

/* PROJECT.INI of the data folder, when it holds a project: its name and
 * where a new game starts. 0 when the folder holds no project. */
int project_settings(char *name, size_t name_size, int *start_floor, int *start_room);

#endif /* AITD_PROJECT_H */
