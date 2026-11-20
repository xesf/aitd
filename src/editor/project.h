/*
 * project.h - a game made with the engine (project.c): its sources, a new
 * one from the starter kit, and the data the engine reads built from them.
 */

#ifndef AITD_PROJECT_H
#define AITD_PROJECT_H

#include <stddef.h>

#include "aitd.h"
#include "editor/writer.h"

enum { PROJECT_ROOMS = 64, PROJECT_CAMERAS = 64, PROJECT_BOXES = 256 };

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

/* Writes the drawing as backgrounds/NN_MM_draft.png, to paint over. */
int project_export_draft(const char *dir, int floor, const struct project_floor *f, int c);

/* The bounds of a room's collision boxes: x1 x2 z1 z2. */
void project_room_bounds(const struct wr_room *room, s16 *out);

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
