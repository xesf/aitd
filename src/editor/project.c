/*
 * project.c - a game made with the engine: its source files, a new one
 * made from the starter kit, and the pack step that builds the data the
 * engine reads.
 *
 * A project is a folder of text files and a few binary ones:
 *
 *   project.ini     name=, start_floor=, start_room=
 *   floorNN.txt     the rooms and cameras of floor NN:
 *                     room <n> <x> <y> <z>        position in tenths
 *                     hard <x1 x2 y1 y2 z1 z2> <parameter> <type>
 *                     zone <x1 x2 y1 y2 z1 z2> <parameter> <type>
 *                     camera <n> <alpha beta gamma> <x y z> <z offset>
 *                            <focal x> <focal y>  as in the camera record
 *                     view <room>                 the last camera shows it
 *                   boxes and zones belong to the last room
 *   objects.txt     object <n> field=value ...     (OBJETS.ITD's fields)
 *   texts.txt       @<id>:<text> lines
 *   life/NNN.life   life script NNN as text (life_text.c)
 *   tracks/NNN.track  track NNN as text (track_text.c)
 *   sounds/NNN.wav  sample NNN, a WAVE file (made mono 8 bit)
 *   music/NNN.mid   music NNN, a standard MIDI file
 *   bodies/NNN.body, anims/NNN.anim  bodies and animations as the engine
 *                   reads them (the kit makes the first ones), or
 *   bodies/NNN.obj  a static body from an OBJ file
 *
 * project_pack writes the engine's files into the project's build folder,
 * with PROJECT.INI, which tells the engine the folder holds a project
 * (game.c). Backgrounds are drawn from the rooms' boxes (kit.c) until a
 * project has pictures of its own; masks are empty.
 */

#if !defined(_WIN32) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700       /* realpath */
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "pak.h"
#include "platform.h"
#include "world.h"
#include "editor/kit.h"
#include "editor/png.h"
#include "editor/project.h"
#include "editor/writer.h"

enum { MAX_ROOMS = PROJECT_ROOMS, MAX_CAMERAS = PROJECT_CAMERAS, MAX_BOXES = PROJECT_BOXES,
       MAX_ENTRIES = 1024, MAX_MASKS = 16, MAX_SOUNDS = 256 };

/* The masks of a camera: per view, the boxes that hide what stands behind
 * them, each a mask and the zone (tenths) where an actor is behind it. */
struct masks {
    int count[MAX_ROOMS];
    struct wbuf mask[MAX_ROOMS][MAX_MASKS];
    s16 zone[MAX_ROOMS][MAX_MASKS][4];
};

static char s_error[1400];

const char *project_error(void)
{
    return s_error;
}

static void error(const char *what, const char *name)
{
    snprintf(s_error, sizeof(s_error), "%s: %s", name, what);
}

static void path_of(char *out, size_t size, const char *dir, const char *name)
{
    snprintf(out, size, "%s/%s", dir, name);
}

static int write_file(const char *dir, const char *name, const void *data, size_t size)
{
    char path[1100];
    FILE *f;
    int ok;

    path_of(path, sizeof(path), dir, name);
    f = fopen(path, "wb");
    if (f == NULL) {
        error("cannot be written", path);
        return 0;
    }
    ok = fwrite(data, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        error("cannot be written", path);
    }
    return ok;
}

static int write_text(const char *dir, const char *name, const char *text)
{
    return write_file(dir, name, text, strlen(text));
}

static int write_buffer(const char *dir, const char *name, struct wbuf *b)
{
    int ok = !b->failed && write_file(dir, name, b->data, b->size);

    wb_free(b);
    return ok;
}

/* A whole file, NUL terminated; NULL when it is not there. */
static u8 *read_file(const char *dir, const char *name, u32 *size)
{
    char path[1100];
    FILE *f;
    long n;
    u8 *data;

    path_of(path, sizeof(path), dir, name);
    if ((f = fopen(path, "rb")) == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc((size_t)n + 1);
    if (data != NULL && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (data != NULL) {
        data[n] = 0;
        *size = (u32)n;
    }
    return data;
}

/* ---- a new project ------------------------------------------------------- */

static const char s_player_life[] =
    "; The player: the arrow keys walk, turn and step back (ANIM_MOVE takes\n"
    "; the animations to stand, walk, run, stop, step back, turn right and\n"
    "; turn left).\n"
    "DO_MOVE\n"
    "ANIM_MOVE 0 1 1 0 2 0 0\n"
    "; a step sound (sounds/000.wav) on frames 0 and 2 of the walk\n"
    "ANIM_SAMPLE 0 1 0\n"
    "ANIM_SAMPLE 0 1 2\n"
    "; the tune (music/000.mid); asking for the one playing does nothing\n"
    "MUSIC 0\n"
    "END\n";

int project_new(const char *dir)
{
    char sub[1100], text[2048];
    struct wbuf b;
    s16 alpha = 0, beta = 0;
    /* the camera in a corner, high up, looking at the middle of the room */
    s16 eye[3] = { 2600, -2600, -2600 };

    s_error[0] = '\0';
    platform_make_dir(dir);
    if (!platform_is_directory(dir)) {
        error("cannot be made", dir);
        return 0;
    }
    path_of(sub, sizeof(sub), dir, "life");
    platform_make_dir(sub);
    path_of(sub, sizeof(sub), dir, "bodies");
    platform_make_dir(sub);
    path_of(sub, sizeof(sub), dir, "anims");
    platform_make_dir(sub);
    path_of(sub, sizeof(sub), dir, "tracks");
    platform_make_dir(sub);
    path_of(sub, sizeof(sub), dir, "sounds");
    platform_make_dir(sub);
    path_of(sub, sizeof(sub), dir, "music");
    platform_make_dir(sub);

    if (!write_text(dir, "project.ini",
                    "; A game made with the engine (docs/editor-plan.md)\n"
                    "name=New Game\n"
                    "start_floor=0\n"
                    "start_room=0\n")) {
        return 0;
    }
    kit_aim(eye[0], eye[1], eye[2], 0, -800, 0, &alpha, &beta);
    snprintf(text, sizeof(text),
             "; Floor 0. Units: a room's boxes in its own coordinates, y down,\n"
             "; the floor at 0. Positions of rooms and cameras in tenths.\n"
             "room 0 0 0 0\n"
             "; the walls\n"
             "hard -3200 -3000 -2400 0 -3200 3200 0 3\n"
             "hard 3000 3200 -2400 0 -3200 3200 0 3\n"
             "hard -3200 3200 -2400 0 -3200 -3000 0 3\n"
             "hard -3200 3200 -2400 0 3000 3200 0 3\n"
             "; a crate\n"
             "hard 800 1600 -800 0 600 1400 0 3\n"
             "; camera <n> <alpha beta gamma> <x y z> <z offset> <focal x y>\n"
             "camera 0 %d %d 0 %d %d %d 1280 286 239\n"
             "view 0\n",
             alpha, beta, eye[0] / 10, -eye[1] / 10, -eye[2] / 10);
    if (!write_text(dir, "floor00.txt", text)) {
        return 0;
    }
    if (!write_text(dir, "objects.txt",
                    "; object <n> field=value ...; fields not given are -1 or 0.\n"
                    "; Object 1 is the player.\n"
                    "object 1 body=0 flags=0x41 zv_type=2 floor=0 room=0 x=0 y=0 z=0 beta=0 "
                    "life=0 life_mode=1 anim=0 anim_type=1 track_mode=1\n"
                    "; Object 2 walks track 0 round the room. It starts facing its\n"
                    "; first point: a point straight behind does not turn it.\n"
                    "object 2 body=0 flags=0x41 zv_type=2 floor=0 room=0 x=-2200 y=0 z=-2200 beta=512 "
                    "life=1 life_mode=1 anim=1 anim_type=1 track_mode=3 track_number=0\n")) {
        return 0;
    }
    if (!write_text(dir, "texts.txt",
                    "@1:New Game\r\n"
                    "@10:You cannot carry any more.\r\n"
                    "@11:New game\r\n@12:Load a game\r\n@13:Quit\r\n"
                    "@20:Found:\r\n@21:Leave it\r\n@22:Take it\r\n"
                    "@23:Use\r\n@24:Eat or drink\r\n@25:Read\r\n@26:Reload\r\n@27:Fight\r\n"
                    "@28:Jump\r\n@29:Open or search\r\n@30:Close\r\n@31:Push\r\n@32:Throw\r\n"
                    "@33:Put down\r\n"
                    "@41:Music off\r\n@42:Music on\r\n@43:Sound off\r\n@44:Sound on\r\n"
                    "@45:Save the game\r\n@46:Load a game\r\n@47:Quit\r\n"
                    "@48:Back to the game\r\n@49:Detail low\r\n@50:Detail high\r\n"
                    "@53:Difficulty\r\n")
        || !write_text(dir, "life/000.life", s_player_life)
        || !write_text(dir, "life/001.life",
                       "; A guard: DO_MOVE follows its track (track_mode 3), the walk\n"
                       "; animation carries it forward.\n"
                       "DO_MOVE\n"
                       "ANIM_REPEAT 1\n"
                       "END\n")
        || !write_text(dir, "tracks/000.track",
                       "; Round the room, past the crate. GOTO <room> <x> <z>\n"
                       "GOTO 0 -2200 2200\n"
                       "GOTO 0 2200 2200\n"
                       "GOTO 0 2200 -2200\n"
                       "GOTO 0 -2200 -2200\n"
                       "REWIND\n")) {
        return 0;
    }
    wb_init(&b);
    kit_body(&b);
    if (!write_buffer(dir, "bodies/000.body", &b)) {
        return 0;
    }
    wb_init(&b);
    kit_sound_step(&b);
    if (!write_buffer(dir, "sounds/000.wav", &b)) {
        return 0;
    }
    wb_init(&b);
    kit_music_tune(&b);
    if (!write_buffer(dir, "music/000.mid", &b)) {
        return 0;
    }
    wb_init(&b);
    kit_anim_stand(&b);
    if (!write_buffer(dir, "anims/000.anim", &b)) {
        return 0;
    }
    wb_init(&b);
    kit_anim_walk(&b, 600);
    if (!write_buffer(dir, "anims/001.anim", &b)) {
        return 0;
    }
    wb_init(&b);
    kit_anim_walk(&b, -400);
    return write_buffer(dir, "anims/002.anim", &b);
}

/* ---- reading the sources ------------------------------------------------- */

/* The next line's words, comments dropped; 0 at the end. */
static int next_line(const char **p, char words[][64], int max, int *count)
{
    const char *s = *p;

    *count = 0;
    while (*s != '\0') {
        const char *end = s;

        while (*end != '\0' && *end != '\n') {
            end++;
        }
        while (s < end && *s != ';') {
            int n = 0;

            while (s < end && isspace((unsigned char)*s)) {
                s++;
            }
            if (s >= end || *s == ';') {
                break;
            }
            while (s < end && !isspace((unsigned char)*s) && *s != ';') {
                if (n < 63 && *count < max) {
                    words[*count][n++] = *s;
                }
                s++;
            }
            if (*count < max) {
                words[(*count)++][n] = '\0';
            }
        }
        s = *end == '\n' ? end + 1 : end;
        if (*count > 0) {
            *p = s;
            return 1;
        }
    }
    *p = s;
    return 0;
}

static int ini_int(const char *text, const char *key, int fallback)
{
    size_t n = strlen(key);
    const char *p = text;

    while ((p = strstr(p, key)) != NULL) {
        if ((p == text || p[-1] == '\n') && p[n] == '=') {
            return atoi(p + n + 1);
        }
        p += n;
    }
    return fallback;
}

static int parse_floor(const char *text, struct project_floor *f, const char *name)
{
    char w[16][64];
    int n, k, room = -1, cam = -1;
    const char *p = text;

    memset(f, 0, sizeof(*f));
    while (next_line(&p, w, 16, &n)) {
        if (strcmp(w[0], "room") == 0 && n == 5) {
            room = atoi(w[1]);
            if (room < 0 || room >= MAX_ROOMS) {
                error("a room number is out of range", name);
                return 0;
            }
            f->rooms[room].x = (s16)atoi(w[2]);
            f->rooms[room].y = (s16)atoi(w[3]);
            f->rooms[room].z = (s16)atoi(w[4]);
            f->rooms[room].hardcol = f->boxes[room];
            f->rooms[room].zones = f->zones[room];
            f->room_count = room + 1 > f->room_count ? room + 1 : f->room_count;
        } else if ((strcmp(w[0], "hard") == 0 || strcmp(w[0], "zone") == 0) && n == 9 && room >= 0) {
            struct wr_room *r = &f->rooms[room];
            int hard = w[0][0] == 'h';
            struct wr_box *b;

            if ((hard ? r->hardcol_count : r->zone_count) >= MAX_BOXES) {
                error("too many boxes in a room", name);
                return 0;
            }
            b = hard ? &f->boxes[room][r->hardcol_count++] : &f->zones[room][r->zone_count++];
            for (k = 0; k < 6; k++) {
                b->zv[k] = (s16)atoi(w[1 + k]);
            }
            b->param = (s16)atoi(w[7]);
            b->type = (s16)atoi(w[8]);
        } else if (strcmp(w[0], "camera") == 0 && n == 11) {
            cam = atoi(w[1]);
            if (cam < 0 || cam >= MAX_CAMERAS) {
                error("a camera number is out of range", name);
                return 0;
            }
            for (k = 0; k < 9; k++) {
                f->cameras[cam].head[k] = (s16)atoi(w[2 + k]);
            }
            f->camera_count = cam + 1 > f->camera_count ? cam + 1 : f->camera_count;
        } else if (strcmp(w[0], "mask") == 0 && n == 6 && cam >= 0
                   && f->cameras[cam].mask_count < PROJECT_MASKS) {
            int m = f->cameras[cam].mask_count++;

            f->cameras[cam].masks[m].room = atoi(w[1]);
            for (k = 0; k < 4; k++) {
                f->cameras[cam].masks[m].zone[k] = (s16)atoi(w[2 + k]);
            }
        } else if (strcmp(w[0], "view") == 0 && (n == 2 || n == 6) && cam >= 0
                   && f->cameras[cam].view_count < MAX_ROOMS) {
            int v = f->cameras[cam].view_count++;

            f->cameras[cam].views[v] = atoi(w[1]);
            f->cameras[cam].has_zone[v] = n == 6;
            for (k = 0; n == 6 && k < 4; k++) {
                f->cameras[cam].zone[v][k] = (s16)atoi(w[2 + k]);
            }
        } else {
            snprintf(s_error, sizeof(s_error), "%s: a line is not understood: %s", name, w[0]);
            return 0;
        }
    }
    return 1;
}

int project_floor_load(const char *dir, int floor, struct project_floor *f)
{
    char name[32];
    u32 size;
    u8 *text;
    int ok;

    s_error[0] = '\0';
    snprintf(name, sizeof(name), "floor%02d.txt", floor);
    if ((text = read_file(dir, name, &size)) == NULL) {
        error("is missing", name);
        return 0;
    }
    ok = parse_floor((const char *)text, f, name);
    free(text);
    return ok;
}

static void put_boxes(struct wbuf *b, const char *kind, const struct wr_box *boxes, int count)
{
    char line[160];
    int i;

    for (i = 0; i < count; i++) {
        const struct wr_box *x = &boxes[i];

        snprintf(line, sizeof(line), "%s %d %d %d %d %d %d %d %d\n", kind, x->zv[0], x->zv[1],
                 x->zv[2], x->zv[3], x->zv[4], x->zv[5], x->param, x->type);
        wb_bytes(b, line, strlen(line));
    }
}

int project_floor_save(const char *dir, int floor, const struct project_floor *f)
{
    struct wbuf b;
    char line[200], name[32];
    int r, c, v;

    s_error[0] = '\0';
    wb_init(&b);
    snprintf(line, sizeof(line),
             "; Floor %d, written by the editor. Boxes in the room's units, y down;\n"
             "; room and camera positions in tenths (docs/projects.md).\n", floor);
    wb_bytes(&b, line, strlen(line));
    for (r = 0; r < f->room_count; r++) {
        const struct wr_room *room = &f->rooms[r];

        snprintf(line, sizeof(line), "room %d %d %d %d\n", r, room->x, room->y, room->z);
        wb_bytes(&b, line, strlen(line));
        put_boxes(&b, "hard", room->hardcol, room->hardcol_count);
        put_boxes(&b, "zone", room->zones, room->zone_count);
    }
    for (c = 0; c < f->camera_count; c++) {
        const s16 *h = f->cameras[c].head;

        snprintf(line, sizeof(line), "camera %d %d %d %d %d %d %d %d %d %d\n", c, h[0], h[1],
                 h[2], h[3], h[4], h[5], h[6], h[7], h[8]);
        wb_bytes(&b, line, strlen(line));
        for (v = 0; v < f->cameras[c].view_count; v++) {
            const s16 *z = f->cameras[c].zone[v];

            if (f->cameras[c].has_zone[v]) {
                snprintf(line, sizeof(line), "view %d %d %d %d %d\n", f->cameras[c].views[v], z[0],
                         z[1], z[2], z[3]);
            } else {
                snprintf(line, sizeof(line), "view %d\n", f->cameras[c].views[v]);
            }
            wb_bytes(&b, line, strlen(line));
        }
        for (v = 0; v < f->cameras[c].mask_count; v++) {
            const s16 *z = f->cameras[c].masks[v].zone;

            snprintf(line, sizeof(line), "mask %d %d %d %d %d\n", f->cameras[c].masks[v].room,
                     z[0], z[1], z[2], z[3]);
            wb_bytes(&b, line, strlen(line));
        }
    }
    snprintf(name, sizeof(name), "floor%02d.txt", floor);
    return write_buffer(dir, name, &b);
}

const char *project_dir(void)
{
    static char dir[1024];
    char path[1024], text[4096];
    FILE *f;
    size_t n, k = 0;
    const char *p;

    if (!platform_resolve_path("PROJECT.INI", path, sizeof(path)) || (f = fopen(path, "rb")) == NULL) {
        return NULL;
    }
    n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = '\0';
    p = strstr(text, "\nproject_dir=");
    if (p == NULL) {
        return NULL;
    }
    p += 13;
    while (p[k] != '\0' && p[k] != '\r' && p[k] != '\n' && k + 1 < sizeof(dir)) {
        dir[k] = p[k];
        k++;
    }
    dir[k] = '\0';
    return dir;
}

/* The bounds of a room's collision boxes, x1 x2 z1 z2. */
void project_room_bounds(const struct wr_room *r, s16 *out)
{
    int i;

    out[0] = out[2] = 32767;
    out[1] = out[3] = -32767;
    for (i = 0; i < r->hardcol_count; i++) {
        const s16 *z = r->hardcol[i].zv;

        out[0] = z[0] < out[0] ? z[0] : out[0];
        out[1] = z[1] > out[1] ? z[1] : out[1];
        out[2] = z[4] < out[2] ? z[4] : out[2];
        out[3] = z[5] > out[3] ? z[5] : out[3];
    }
    if (r->hardcol_count == 0) {
        out[0] = out[2] = -2000;
        out[1] = out[3] = 2000;
    }
}

/* ---- a room next to another --------------------------------------------- */

enum { WALL = 200, DOOR_HALF = 600 };

/* Takes the rectangle x1 x2 z1 z2 out of the room's collision boxes: a
 * box it overlaps is replaced by the up to four pieces round it. 0 when
 * the room has no room for the pieces. */
static int carve(struct wr_room *r, const s16 *hole)
{
    int i;

    for (i = 0; i < r->hardcol_count; i++) {
        struct wr_box b = r->hardcol[i], piece;
        s16 *z = b.zv;
        int k, n = 0;
        struct wr_box pieces[4];

        if (z[0] >= hole[1] || z[1] <= hole[0] || z[4] >= hole[3] || z[5] <= hole[2]) {
            continue;
        }
        /* along x, the whole depth; then along z, what lies over the hole */
        piece = b;
        if (z[0] < hole[0]) {
            piece.zv[1] = hole[0];
            pieces[n++] = piece;
        }
        piece = b;
        if (z[1] > hole[1]) {
            piece.zv[0] = hole[1];
            pieces[n++] = piece;
        }
        piece = b;
        piece.zv[0] = z[0] > hole[0] ? z[0] : hole[0];
        piece.zv[1] = z[1] < hole[1] ? z[1] : hole[1];
        if (z[4] < hole[2]) {
            struct wr_box p = piece;

            p.zv[5] = hole[2];
            pieces[n++] = p;
        }
        if (z[5] > hole[3]) {
            struct wr_box p = piece;

            p.zv[4] = hole[3];
            pieces[n++] = p;
        }
        if (r->hardcol_count - 1 + n > PROJECT_BOXES) {
            return 0;
        }
        memmove(&r->hardcol[i], &r->hardcol[i + 1],
                sizeof(r->hardcol[0]) * (size_t)(r->hardcol_count - i - 1));
        r->hardcol_count--;
        for (k = 0; k < n; k++) {
            r->hardcol[r->hardcol_count++] = pieces[k];
        }
        i--;
    }
    return 1;
}

static void add_zone(struct wr_room *r, const s16 *xz, s16 room)
{
    struct wr_box *b = &r->zones[r->zone_count++];

    memset(b, 0, sizeof(*b));
    b->zv[0] = xz[0];
    b->zv[1] = xz[1];
    b->zv[2] = -2400;
    b->zv[3] = 0;
    b->zv[4] = xz[2];
    b->zv[5] = xz[3];
    b->type = ZONE_ROOM_LINK;
    b->param = room;
}

int project_room_add(struct project_floor *f, int from, int side)
{
    static const s16 head[9] = { 76, 896, 0, 0, 0, 0, 1280, 286, 239 };
    struct wr_room *a, *nr;
    s16 b[4], wall[4], door_a[4], door_b[4], zone_a[4], zone_b[4], offset[2] = { 0, 0 };
    int n = f->room_count, axis = side >> 1, sign = (side & 1) ? -1 : 1, i, c;
    int lo = axis ? 2 : 0, lat = axis ? 0 : 2, edge, extent, centre;

    if (from < 0 || from >= n || side < 0 || side > 3) {
        snprintf(s_error, sizeof(s_error), "there is no room %d", from);
        return -1;
    }
    if (n >= PROJECT_ROOMS || f->camera_count >= PROJECT_CAMERAS
        || f->rooms[from].zone_count >= PROJECT_BOXES) {
        snprintf(s_error, sizeof(s_error), "the floor has no room for another room");
        return -1;
    }
    a = &f->rooms[from];
    project_room_bounds(a, b);
    extent = b[lo + 1] - b[lo];
    if (extent <= 2 * WALL || b[lat + 1] - b[lat] <= 2 * DOOR_HALF + 2 * WALL) {
        snprintf(s_error, sizeof(s_error), "room %d is too small for a door", from);
        return -1;
    }

    /* the new room has the same size, and its wall on this side lies on
     * the room's own wall */
    nr = &f->rooms[n];
    memset(nr, 0, sizeof(*nr));
    nr->hardcol = f->boxes[n];
    nr->zones = f->zones[n];
    for (i = 0; i < 4; i++) {
        struct wr_box *w = &nr->hardcol[nr->hardcol_count++];

        memset(w, 0, sizeof(*w));
        w->zv[0] = b[0];
        w->zv[1] = b[1];
        w->zv[2] = -2400;
        w->zv[3] = 0;
        w->zv[4] = b[2];
        w->zv[5] = b[3];
        w->type = HARDCOL_BLOCK;
        /* 0 and 1 the walls across x, 2 and 3 the walls across z */
        if (i < 2) {
            w->zv[i == 0 ? 1 : 0] = (s16)(i == 0 ? b[0] + WALL : b[1] - WALL);
        } else {
            w->zv[i == 2 ? 5 : 4] = (s16)(i == 2 ? b[2] + WALL : b[3] - WALL);
        }
    }
    offset[axis] = (s16)(sign * (extent - WALL));
    nr->x = (s16)(a->x + offset[0] / 10);
    nr->y = a->y;
    nr->z = (s16)(a->z - offset[1] / 10);

    /* the door: the wall's middle, in both rooms' frames. Each room's link
     * is the half of the wall's depth nearer the other room, less a gap,
     * so that a step through one does not land in the other. */
    edge = sign > 0 ? b[lo + 1] : b[lo];
    centre = (b[lat] + b[lat + 1]) / 2;
    wall[lat] = (s16)(centre - DOOR_HALF);
    wall[lat + 1] = (s16)(centre + DOOR_HALF);
    memcpy(door_a, wall, sizeof(wall));
    memcpy(zone_a, wall, sizeof(wall));
    memcpy(zone_b, wall, sizeof(wall));
    door_a[lo] = (s16)(sign > 0 ? edge - WALL : edge);
    door_a[lo + 1] = (s16)(sign > 0 ? edge : edge + WALL);
    zone_a[lo] = (s16)(sign > 0 ? edge - WALL / 4 : edge);
    zone_a[lo + 1] = (s16)(sign > 0 ? edge : edge + WALL / 4);
    memcpy(door_b, door_a, sizeof(door_a));
    door_b[lo] = (s16)(door_a[lo] - offset[axis]);
    door_b[lo + 1] = (s16)(door_a[lo + 1] - offset[axis]);
    /* the far side of the new room's wall, from the old room's side */
    zone_b[lo] = (s16)(sign > 0 ? door_b[lo] : door_b[lo + 1] - WALL / 4);
    zone_b[lo + 1] = (s16)(sign > 0 ? door_b[lo] + WALL / 4 : door_b[lo + 1]);
    if (!carve(a, door_a) || !carve(nr, door_b)) {
        snprintf(s_error, sizeof(s_error), "room %d has too many boxes for a door", from);
        return -1;
    }
    add_zone(a, zone_a, (s16)n);
    add_zone(nr, zone_b, (s16)from);
    f->room_count = n + 1;

    /* a camera in a corner of the new room, looking at its middle */
    c = f->camera_count++;
    memset(&f->cameras[c], 0, sizeof(f->cameras[c]));
    memcpy(f->cameras[c].head, head, sizeof(head));
    {
        s16 cx = (s16)(b[1] - 600), cz = (s16)(b[2] + 600), cy = -2600, *h = f->cameras[c].head;

        h[3] = (s16)(nr->x + cx / 10);
        h[4] = (s16)(nr->y - cy / 10);
        h[5] = (s16)(nr->z - cz / 10);
        kit_aim(cx, cy, cz, (s16)((b[0] + b[1]) / 2), -800, (s16)((b[2] + b[3]) / 2), &h[0], &h[1]);
    }
    f->cameras[c].views[0] = n;
    f->cameras[c].view_count = 1;
    return n;
}

/* A view's four lists (formats.md, "Camera record"): the mask zones, the
 * camera zone over the room's bounds (tenths), no background animations,
 * and a view rectangle over everything. */
static void camera_record(struct wbuf *out, const struct project_floor *f, int c,
                          const struct masks *m)
{
    static struct wr_camera cam;
    static u8 lists[MAX_ROOMS * 4][2 + MAX_MASKS * 10 + 64];
    int v, view_size = 16;

    memset(&cam, 0, sizeof(cam));
    memcpy(cam.head, f->cameras[c].head, sizeof(cam.head));
    cam.view_count = f->cameras[c].view_count;
    for (v = 0; v < cam.view_count; v++) {
        int room = f->cameras[c].views[v], k;
        s16 b[4];
        struct wbuf l;

        project_room_bounds(&f->rooms[room], b);
        if (f->cameras[c].has_zone[v]) {
            /* x1 z1 x2 z2 into the x1 x2 z1 z2 of the bounds */
            b[0] = f->cameras[c].zone[v][0];
            b[2] = f->cameras[c].zone[v][1];
            b[1] = f->cameras[c].zone[v][2];
            b[3] = f->cameras[c].zone[v][3];
        }
        cam.views[v].room = (s16)room;
        for (k = 0; k < 4; k++) {
            int at = v * 4 + k;

            wb_init(&l);
            if (k == 1) {
                wb_u16(&l, 1);          /* one polygon of four points */
                wb_u16(&l, 4);
                wb_u16(&l, (u16)(b[0] / 10));
                wb_u16(&l, (u16)(b[2] / 10));
                wb_u16(&l, (u16)(b[1] / 10));
                wb_u16(&l, (u16)(b[2] / 10));
                wb_u16(&l, (u16)(b[1] / 10));
                wb_u16(&l, (u16)(b[3] / 10));
                wb_u16(&l, (u16)(b[0] / 10));
                wb_u16(&l, (u16)(b[3] / 10));
            } else if (k == 0) {
                int z;

                wb_u16(&l, (u16)m->count[v]);   /* a zone a mask, one rectangle */
                for (z = 0; z < m->count[v]; z++) {
                    wb_u16(&l, 1);
                    wb_u16(&l, (u16)m->zone[v][z][0]);
                    wb_u16(&l, (u16)m->zone[v][z][1]);
                    wb_u16(&l, (u16)m->zone[v][z][2]);
                    wb_u16(&l, (u16)m->zone[v][z][3]);
                }
            } else if (k == 3) {
                wb_u16(&l, 1);
                wb_u16(&l, (u16)-32000);
                wb_u16(&l, (u16)-32000);
                wb_u16(&l, 32000);
                wb_u16(&l, 32000);
            } else {
                wb_u16(&l, 0);
            }
            memcpy(lists[at], l.data, l.size);
            cam.lists[at] = lists[at];
            cam.list_size[at] = (u32)l.size;
            cam.views[v].list[k] = at;
            wb_free(&l);
        }
    }
    cam.list_count = cam.view_count * 4;
    camera_build(out, &cam, view_size);
}

/* The camera's background, drawn in the frame of the first room it shows,
 * and a mask for each box that is not a wall: what stands behind the box,
 * seen from the camera, is the zone from the box to the room's far side. */
/* ---- pictures of your own ----------------------------------------------- */

/* Palette entries a picture may take: not the interface's (0..15), not
 * the figures' ramps (KIT_SKIN to KIT_HAIR), not the whites (240..255). */
static int free_entry(int i)
{
    return i >= 16 && i < 240
        && !(i >= KIT_RAMP_BASE + KIT_SKIN * 16 && i < KIT_RAMP_BASE + (KIT_HAIR + 1) * 16);
}

struct cbox {
    int lo[3], hi[3];
    int first, count;           /* into the colour list */
    long pixels;
};

static int s_channel;
static u16 *s_colours;          /* 5 bit RGB, one per colour the picture has */
static long *s_counts;          /* pixels per 5 bit colour */

static int channel(u16 c, int k)
{
    return (c >> (10 - 5 * k)) & 31;
}

static int by_channel(const void *a, const void *b)
{
    return channel(*(const u16 *)a, s_channel) - channel(*(const u16 *)b, s_channel);
}

static void box_shrink(struct cbox *b)
{
    int i, k;

    b->pixels = 0;
    for (k = 0; k < 3; k++) {
        b->lo[k] = 31;
        b->hi[k] = 0;
    }
    for (i = b->first; i < b->first + b->count; i++) {
        u16 c = s_colours[i];

        b->pixels += s_counts[c];
        for (k = 0; k < 3; k++) {
            b->lo[k] = channel(c, k) < b->lo[k] ? channel(c, k) : b->lo[k];
            b->hi[k] = channel(c, k) > b->hi[k] ? channel(c, k) : b->hi[k];
        }
    }
}

/* Median cut of a 320 x 200 RGB picture into the free entries of the kit
 * palette (6 bit), and the picture in those entries. */
static int quantize(const u8 *rgb, u8 *pixels, u8 *palette)
{
    static struct cbox boxes[256];
    static u8 index_of[32768];
    int slots[256], slot_count = 0, n = 0, count = 0, i, k;

    for (i = 0; i < 256; i++) {
        if (free_entry(i)) {
            slots[slot_count++] = i;
        }
    }
    s_counts = calloc(32768, sizeof(*s_counts));
    s_colours = malloc(32768 * sizeof(*s_colours));
    if (s_counts == NULL || s_colours == NULL) {
        free(s_counts);
        free(s_colours);
        return 0;
    }
    for (i = 0; i < 64000; i++) {
        u16 c = (u16)((rgb[i * 3] >> 3) << 10 | (rgb[i * 3 + 1] >> 3) << 5 | rgb[i * 3 + 2] >> 3);

        if (s_counts[c]++ == 0) {
            s_colours[count++] = c;
        }
    }
    boxes[0].first = 0;
    boxes[0].count = count;
    box_shrink(&boxes[0]);
    n = 1;
    while (n < slot_count) {
        /* split the box with the most pixels that can still be split */
        int best = -1, axis = 0, cut;
        long most = 0;

        for (i = 0; i < n; i++) {
            if (boxes[i].count > 1 && boxes[i].pixels > most) {
                most = boxes[i].pixels;
                best = i;
            }
        }
        if (best < 0) {
            break;
        }
        for (k = 1; k < 3; k++) {
            if (boxes[best].hi[k] - boxes[best].lo[k] > boxes[best].hi[axis] - boxes[best].lo[axis]) {
                axis = k;
            }
        }
        s_channel = axis;
        qsort(s_colours + boxes[best].first, (size_t)boxes[best].count, sizeof(u16), by_channel);
        {
            long half = boxes[best].pixels / 2, seen = 0;

            for (cut = 0; cut < boxes[best].count - 1; cut++) {
                seen += s_counts[s_colours[boxes[best].first + cut]];
                if (seen >= half) {
                    break;
                }
            }
        }
        boxes[n].first = boxes[best].first + cut + 1;
        boxes[n].count = boxes[best].count - cut - 1;
        boxes[best].count = cut + 1;
        box_shrink(&boxes[best]);
        box_shrink(&boxes[n]);
        n++;
    }
    kit_palette(palette);
    for (i = 0; i < n; i++) {
        long sum[3] = { 0, 0, 0 };
        int j;

        for (j = boxes[i].first; j < boxes[i].first + boxes[i].count; j++) {
            for (k = 0; k < 3; k++) {
                sum[k] += (long)channel(s_colours[j], k) * s_counts[s_colours[j]];
            }
        }
        for (k = 0; k < 3; k++) {
            /* 5 bits to 6 */
            palette[slots[i] * 3 + k] = (u8)(boxes[i].pixels > 0 ? sum[k] * 2 / boxes[i].pixels : 0);
        }
        for (j = boxes[i].first; j < boxes[i].first + boxes[i].count; j++) {
            index_of[s_colours[j]] = (u8)slots[i];
        }
    }
    for (i = 0; i < 64000; i++) {
        u16 c = (u16)((rgb[i * 3] >> 3) << 10 | (rgb[i * 3 + 1] >> 3) << 5 | rgb[i * 3 + 2] >> 3);

        pixels[i] = index_of[c];
    }
    free(s_counts);
    free(s_colours);
    return 1;
}

static void picture_name(char *out, size_t size, int floor, int c, int draft)
{
    snprintf(out, size, "backgrounds/%02d_%02d%s.png", floor, c, draft ? "_draft" : "");
}

/* The project's picture for camera c of the floor, at 320 x 200 in the
 * kit palette's free entries: 1, or 0 when it has none, or -1 when it
 * does not read (s_error). */
static int own_picture(const char *dir, int floor, int c, u8 *pixels, u8 *palette)
{
    char name[64];
    u32 size;
    u8 *file, *rgb, *scaled;
    const char *why;
    int w, h, x, y, ok;

    picture_name(name, sizeof(name), floor, c, 0);
    if (dir == NULL || (file = read_file(dir, name, &size)) == NULL) {
        return 0;
    }
    rgb = png_decode(file, size, &w, &h, &why);
    free(file);
    if (rgb == NULL) {
        error(why, name);
        return -1;
    }
    scaled = malloc(64000 * 3);
    if (scaled == NULL) {
        free(rgb);
        error("out of memory", name);
        return -1;
    }
    for (y = 0; y < 200; y++) {
        for (x = 0; x < 320; x++) {
            memcpy(scaled + (y * 320 + x) * 3, rgb + ((size_t)(y * h / 200) * w + x * w / 320) * 3, 3);
        }
    }
    free(rgb);
    ok = quantize(scaled, pixels, palette);
    free(scaled);
    if (!ok) {
        error("out of memory", name);
        return -1;
    }
    return 1;
}

static int painted_masks(const char *dir, int floor, const struct project_floor *f, int c,
                         struct masks *m);

/* the last background's owners: the scene box at each pixel, and each
 * scene box's view and box (project_box_pixels) */
static u8 s_owner[64000];
static int s_view_of[256], s_box_of[256], s_owner_boxes;

static void background(u8 *pixels, const struct project_floor *f, int c, struct masks *m)
{
    static struct kit_scene scene;
    u8 *owner = s_owner;
    int *view_of = s_view_of, *box_of = s_box_of;
    const s16 *h = f->cameras[c].head;
    const struct wr_room *base;
    int v, i;

    memset(&scene, 0, sizeof(scene));
    memset(m->count, 0, sizeof(m->count));
    if (f->cameras[c].view_count == 0) {
        memset(pixels, 0, 64000);
        return;
    }
    base = &f->rooms[f->cameras[c].views[0]];
    scene.camera[0] = h[0];
    scene.camera[1] = h[1];
    scene.camera[2] = h[2];
    scene.camera[3] = (s16)((h[3] - base->x) * 10);
    scene.camera[4] = (s16)((base->y - h[4]) * 10);
    scene.camera[5] = (s16)((base->z - h[5]) * 10);
    scene.camera[6] = h[6];
    scene.camera[7] = h[7];
    scene.camera[8] = h[8];
    scene.floor[0] = scene.floor[2] = 32767;
    scene.floor[1] = scene.floor[3] = -32767;
    for (v = 0; v < f->cameras[c].view_count; v++) {
        const struct wr_room *r = &f->rooms[f->cameras[c].views[v]];
        /* zv_to_room from this room into the base room */
        s16 dx = (s16)((base->x - r->x) * 10), dy = (s16)((base->y - r->y) * 10);
        s16 dz = (s16)((base->z - r->z) * 10), b[4];

        project_room_bounds(r, b);
        scene.floor[0] = (s16)(b[0] - dx) < scene.floor[0] ? (s16)(b[0] - dx) : scene.floor[0];
        scene.floor[1] = (s16)(b[1] - dx) > scene.floor[1] ? (s16)(b[1] - dx) : scene.floor[1];
        scene.floor[2] = (s16)(b[2] + dz) < scene.floor[2] ? (s16)(b[2] + dz) : scene.floor[2];
        scene.floor[3] = (s16)(b[3] + dz) > scene.floor[3] ? (s16)(b[3] + dz) : scene.floor[3];
        for (i = 0; i < r->hardcol_count && scene.box_count < 256; i++) {
            const s16 *z = r->hardcol[i].zv;
            s16 *o = scene.boxes[scene.box_count];

            o[0] = (s16)(z[0] - dx);
            o[1] = (s16)(z[1] - dx);
            o[2] = (s16)(z[2] + dy);
            o[3] = (s16)(z[3] + dy);
            o[4] = (s16)(z[4] + dz);
            o[5] = (s16)(z[5] + dz);
            view_of[scene.box_count] = v;
            box_of[scene.box_count] = i;
            scene.ramps[scene.box_count++] = z[3] - z[2] < 1200 ? KIT_CRATE : KIT_WALL;
        }
    }
    kit_background(pixels, owner, &scene);
    s_owner_boxes = scene.box_count;

    for (i = 0; i < scene.box_count; i++) {
        int v = view_of[i], n = m->count[v];
        const struct wr_room *r = &f->rooms[f->cameras[c].views[v]];
        const s16 *z = r->hardcol[box_of[i]].zv;
        s16 b[4];
        /* the camera in this room's frame */
        long cx = (long)(h[3] - r->x) * 10, cz = (long)(r->z - h[5]) * 10;

        if (scene.ramps[i] == KIT_WALL || n >= MAX_MASKS) {
            continue;
        }
        wb_init(&m->mask[v][n]);
        if (!kit_mask(&m->mask[v][n], owner, i)) {
            wb_free(&m->mask[v][n]);
            continue;
        }
        project_room_bounds(r, b);
        m->zone[v][n][0] = (s16)((cx > (z[0] + z[1]) / 2 ? b[0] : z[0]) / 10);
        m->zone[v][n][2] = (s16)((cx > (z[0] + z[1]) / 2 ? z[1] : b[1]) / 10);
        m->zone[v][n][1] = (s16)((cz > (z[4] + z[5]) / 2 ? b[2] : z[4]) / 10);
        m->zone[v][n][3] = (s16)((cz > (z[4] + z[5]) / 2 ? z[5] : b[3]) / 10);
        m->count[v] = n + 1;
    }
}

static int pack_floor(const char *dir, const char *out_dir, int floor)
{
    static struct project_floor f;
    static u8 pictures[MAX_CAMERAS][64000 + 768];
    static struct masks cam_masks[MAX_CAMERAS];
    char name[32];
    u8 *text;
    u32 size;
    struct wbuf rooms, cams, room_bufs[MAX_ROOMS], cam_bufs[MAX_CAMERAS], file, masks[MAX_CAMERAS];
    struct wr_entry e[MAX_ROOMS > MAX_CAMERAS ? MAX_ROOMS : MAX_CAMERAS];
    u8 palette[AITD_PALETTE_BYTES];
    int r, c, v, ok;

    snprintf(name, sizeof(name), "floor%02d.txt", floor);
    if ((text = read_file(dir, name, &size)) == NULL) {
        return -1;                      /* no such floor */
    }
    free(text);
    if (!project_floor_load(dir, floor, &f)) {
        return 0;
    }
    /* each room lists the cameras that show it */
    for (r = 0; r < f.room_count; r++) {
        f.rooms[r].camera_count = 0;
        for (c = 0; c < f.camera_count; c++) {
            for (v = 0; v < f.cameras[c].view_count; v++) {
                if (f.cameras[c].views[v] == r && f.rooms[r].camera_count < 64) {
                    f.rooms[r].cameras[f.rooms[r].camera_count++] = (s16)c;
                }
            }
        }
    }
    for (r = 0; r < f.room_count; r++) {
        wb_init(&room_bufs[r]);
        room_build(&room_bufs[r], &f.rooms[r]);
        e[r].data = room_bufs[r].data;
        e[r].size = (u32)room_bufs[r].size;
        e[r].tail = NULL;
        e[r].tail_size = 0;
    }
    wb_init(&rooms);
    blob_build(&rooms, e, f.room_count, NULL);
    for (r = 0; r < f.room_count; r++) {
        wb_free(&room_bufs[r]);
    }
    /* backgrounds and masks first: the camera records list the masks */
    kit_palette(palette);
    for (c = 0; c < f.camera_count; c++) {
        int own;

        background(pictures[c], &f, c, &cam_masks[c]);
        memcpy(pictures[c] + 64000, palette, sizeof(palette));
        own = own_picture(dir, floor, c, pictures[c], pictures[c] + 64000);
        if (own < 0 || !painted_masks(dir, floor, &f, c, &cam_masks[c])) {
            return 0;
        }
    }
    for (c = 0; c < f.camera_count; c++) {
        wb_init(&cam_bufs[c]);
        camera_record(&cam_bufs[c], &f, c, &cam_masks[c]);
        e[c].data = cam_bufs[c].data;
        e[c].size = (u32)cam_bufs[c].size;
    }
    wb_init(&cams);
    blob_build(&cams, e, f.camera_count, NULL);
    for (c = 0; c < f.camera_count; c++) {
        wb_free(&cam_bufs[c]);
    }
    e[0].data = rooms.data;
    e[0].size = (u32)rooms.size;
    e[1].data = cams.data;
    e[1].size = (u32)cams.size;
    wb_init(&file);
    pak_build(&file, e, 2);
    snprintf(name, sizeof(name), "ETAGE%02d.PAK", floor);
    ok = write_buffer(out_dir, name, &file);
    wb_free(&rooms);
    wb_free(&cams);

    /* backgrounds: 64000 pixels and a 6 bit palette per camera */
    for (c = 0; c < f.camera_count && ok; c++) {
        e[c].data = pictures[c];
        e[c].size = 64000 + 768;
    }
    wb_init(&file);
    pak_build(&file, e, f.camera_count);
    snprintf(name, sizeof(name), "CAMERA%02d.PAK", floor);
    ok = ok && write_buffer(out_dir, name, &file);

    /* masks: a u32 offset per view to its table, which has a u32 offset
     * per mask, relative to itself (world_mask) */
    for (c = 0; c < f.camera_count && ok; c++) {
        struct masks *m = &cam_masks[c];
        int views = f.cameras[c].view_count > 0 ? f.cameras[c].view_count : 1, z;
        u32 at = (u32)views * 4;

        wb_init(&masks[c]);
        for (v = 0; v < views; v++) {
            int n = v < f.cameras[c].view_count ? m->count[v] : 0;

            wb_u32(&masks[c], at);
            at += (u32)n * 4;
            for (z = 0; z < n; z++) {
                at += (u32)m->mask[v][z].size;
            }
        }
        for (v = 0; v < f.cameras[c].view_count; v++) {
            u32 table = (u32)m->count[v] * 4;

            for (z = 0; z < m->count[v]; z++) {
                wb_u32(&masks[c], table);
                table += (u32)m->mask[v][z].size;
            }
            for (z = 0; z < m->count[v]; z++) {
                wb_bytes(&masks[c], m->mask[v][z].data, m->mask[v][z].size);
                wb_free(&m->mask[v][z]);
            }
        }
        e[c].data = masks[c].data;
        e[c].size = (u32)masks[c].size;
    }
    wb_init(&file);
    pak_build(&file, e, f.camera_count);
    for (c = 0; c < f.camera_count; c++) {
        wb_free(&masks[c]);
    }
    snprintf(name, sizeof(name), "MASK%02d.PAK", floor);
    return ok && write_buffer(out_dir, name, &file);
}

/* objects.txt: object <n> field=value ... */
const char *const g_project_object_fields[27] = {
    "actor", "body", "flags", "zv_type", "found_body", "found_name", "found_flags",
    "found_life", "x", "y", "z", "alpha", "beta", "gamma", "floor", "room", "life_mode",
    "life", "zone_life", "anim", "frame", "anim_type", "next_anim", "track_mode",
    "track_number", "track_position", "mark"
};

void project_object_default(struct world_object *o)
{
    s16 *f = (s16 *)o;
    int k;

    for (k = 0; k < 27; k++) {
        f[k] = -1;
    }
    o->flags = 0;
    o->zv_type = 0;
    o->flags2 = 0;
    o->x = o->y = o->z = 0;
    o->alpha = o->beta = o->gamma = 0;
    o->life_mode = 0;
    o->frame = 0;
    o->anim_type = 0;
    o->track_mode = 0;
    o->position_in_track = 0;
}

int project_objects_load(const char *dir, struct world_object *objects, int max)
{
    char w[40][64];
    u32 size;
    u8 *text = read_file(dir, "objects.txt", &size);
    const char *p = (const char *)text;
    int n, count = 0, i, k;

    s_error[0] = '\0';
    if (text == NULL) {
        error("is missing", "objects.txt");
        return -1;
    }
    for (i = 0; i < max; i++) {
        project_object_default(&objects[i]);
    }
    while (next_line(&p, w, 40, &n)) {
        int index;

        if (strcmp(w[0], "object") != 0 || n < 2 || (index = atoi(w[1])) < 0 || index >= max) {
            error("a line is not an object", "objects.txt");
            free(text);
            return -1;
        }
        count = index + 1 > count ? index + 1 : count;
        for (i = 2; i < n; i++) {
            char *eq = strchr(w[i], '=');

            if (eq == NULL) {
                continue;
            }
            *eq = '\0';
            for (k = 0; k < 27 && strcmp(g_project_object_fields[k], w[i]) != 0; k++) {
            }
            if (k == 27) {
                snprintf(s_error, sizeof(s_error), "objects.txt: no field %s", w[i]);
                free(text);
                return -1;
            }
            ((s16 *)&objects[index])[k] = (s16)strtol(eq + 1, NULL, 0);
        }
    }
    free(text);
    return count;
}

int project_objects_save(const char *dir, const struct world_object *objects, int count)
{
    struct wbuf b;
    char line[64];
    int i, k;
    static const char head[] =
        "; object <n> field=value ...; fields not given are -1, or 0 for the flags,\n"
        "; the position, the angles and the modes. Object 1 is the player.\n"
        "; Written by the editor.\n";

    wb_init(&b);
    wb_bytes(&b, head, strlen(head));
    for (i = 0; i < count; i++) {
        struct world_object d;
        const s16 *f = (const s16 *)&objects[i], *df = (const s16 *)&d;
        int any = 0;

        project_object_default(&d);
        for (k = 0; k < 27; k++) {
            if (f[k] != df[k] && k != 0) {      /* the actor slot is the game's */
                if (!any) {
                    snprintf(line, sizeof(line), "object %d", i);
                    wb_bytes(&b, line, strlen(line));
                    any = 1;
                }
                snprintf(line, sizeof(line), k == 2 ? " %s=0x%x" : " %s=%d",
                         g_project_object_fields[k], k == 2 ? (u16)f[k] : f[k]);
                wb_bytes(&b, line, strlen(line));
            }
        }
        if (!any && i == count - 1) {
            snprintf(line, sizeof(line), "object %d", i);  /* keeps the count */
            wb_bytes(&b, line, strlen(line));
            any = 1;
        }
        if (any) {
            wb_bytes(&b, "\n", 1);
        }
    }
    return write_buffer(dir, "objects.txt", &b);
}

int project_texts_load(const char *dir, struct wr_text_table *table)
{
    u32 size;
    u8 *text = read_file(dir, "texts.txt", &size);
    int ok;

    s_error[0] = '\0';
    if (text == NULL) {
        error("is missing", "texts.txt");
        return 0;
    }
    ok = text_parse(text, size, table);
    free(text);
    return ok;
}

int project_texts_save(const char *dir, const struct wr_text_table *table)
{
    struct wbuf b;

    wb_init(&b);
    text_build(&b, table);
    return write_buffer(dir, "texts.txt", &b);
}

static int pack_objects(const char *dir, const char *out_dir)
{
    static struct world_object objects[MAX_ENTRIES];
    struct wbuf b;
    int count = project_objects_load(dir, objects, MAX_ENTRIES);

    if (count < 0) {
        return 0;
    }
    wb_init(&b);
    objects_build(&b, objects, count);
    return write_buffer(out_dir, "OBJETS.ITD", &b);
}

/* Every <folder>/NNN.<ext> as entry NNN of a container. */
/* ---- sound and music ------------------------------------------------------ */

static u32 le32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

int project_wav_info(const u8 *wav, u32 size, struct project_wav *info)
{
    u32 at = 12;

    memset(info, 0, sizeof(*info));
    if (size < 12 || memcmp(wav, "RIFF", 4) != 0 || memcmp(wav + 8, "WAVE", 4) != 0) {
        snprintf(info->why, sizeof(info->why), "not a WAVE file");
        return 0;
    }
    while (at + 8 <= size) {
        u32 len = le32(wav + at + 4);
        const u8 *body = wav + at + 8;

        if (len > size - at - 8) {
            len = size - at - 8;
        }
        if (memcmp(wav + at, "fmt ", 4) == 0 && len >= 16) {
            info->format = body[0] | (body[1] << 8);
            info->channels = body[2] | (body[3] << 8);
            info->rate = le32(body + 4);
            info->bits = body[14] | (body[15] << 8);
        } else if (memcmp(wav + at, "data", 4) == 0) {
            info->data = body;
            info->data_size = len;
        }
        at += 8 + len + (len & 1);
    }
    if (info->format != 1 || (info->bits != 8 && info->bits != 16) || info->channels < 1
        || info->channels > 2 || info->rate < 4000 || info->rate > 48000 || info->data == NULL) {
        snprintf(info->why, sizeof(info->why), "not 8 or 16 bit PCM, mono or stereo, 4 to 48 kHz");
        return 0;
    }
    info->frames = info->data_size / (u32)(info->channels * info->bits / 8);
    return 1;
}

int project_wav_mono8(const u8 *wav, u32 size, struct wbuf *out, u8 **pcm_out, u32 *frames,
                      u32 *rate)
{
    struct project_wav w;
    u8 *pcm;
    u32 i;

    if (!project_wav_info(wav, size, &w)) {
        return 0;
    }
    pcm = malloc(w.frames > 0 ? w.frames : 1);
    if (pcm == NULL) {
        return 0;
    }
    for (i = 0; i < w.frames; i++) {
        int sum = 0, c;

        for (c = 0; c < w.channels; c++) {
            const u8 *s = w.data + ((size_t)i * w.channels + (size_t)c) * (size_t)(w.bits / 8);

            sum += w.bits == 8 ? s[0] - 128 : (s8)s[1];  /* 16 bit: its high byte */
        }
        pcm[i] = (u8)(128 + sum / w.channels);
    }
    if (out != NULL) {
        kit_wav(out, pcm, w.frames, w.rate);
    }
    if (pcm_out != NULL) {
        *pcm_out = pcm;
        *frames = w.frames;
        *rate = w.rate;
    } else {
        free(pcm);
    }
    return 1;
}

/* sounds/NNN.wav as LISTSAMP.PAK entry NNN, each made mono 8 bit (what
 * the mixer plays), and PRIORITY.ITD, a priority byte a sound. */
static int pack_sounds(const char *dir, const char *out_dir)
{
    static struct wbuf wavs[MAX_SOUNDS];
    static struct wr_entry e[MAX_SOUNDS];
    u8 priority[MAX_SOUNDS];
    int count = 0, i, ok = 1, missing = 0;
    struct wbuf file;
    char name[64];

    memset(e, 0, sizeof(e));
    for (i = 0; i < MAX_SOUNDS && missing < 32; i++) {
        u32 size;
        u8 *data;

        wb_init(&wavs[i]);
        priority[i] = 1;
        snprintf(name, sizeof(name), "sounds/%03d.wav", i);
        if ((data = read_file(dir, name, &size)) == NULL) {
            missing++;
            continue;
        }
        missing = 0;
        count = i + 1;
        if (!project_wav_mono8(data, size, &wavs[i], NULL, NULL, NULL)) {
            struct project_wav info;

            project_wav_info(data, size, &info);
            error(info.why[0] != '\0' ? info.why : "out of memory", name);
            free(data);
            ok = 0;
            break;
        }
        free(data);
        e[i].data = wavs[i].data;
        e[i].size = (u32)wavs[i].size;
    }
    if (ok && count > 0) {
        wb_init(&file);
        pak_build(&file, e, count);
        ok = write_buffer(out_dir, "LISTSAMP.PAK", &file);
    }
    for (i = 0; i < MAX_SOUNDS; i++) {
        wb_free(&wavs[i]);
    }
    if (ok) {
        for (i = count; i < MAX_SOUNDS; i++) {
            priority[i] = 1;
        }
        ok = write_file(out_dir, "Priority.ITD", priority, sizeof(priority));
    }
    return ok;
}

/* music/NNN.mid as MUSIC.PAK entry NNN: standard MIDI files, which the
 * game plays with the host's synthesizer (MUSIC_MIDI, game.c). */
static int pack_music(const char *dir, const char *out_dir)
{
    static u8 *data[MAX_SOUNDS];
    static struct wr_entry e[MAX_SOUNDS];
    int count = 0, i, ok = 1, missing = 0;
    struct wbuf file;
    char name[64];

    memset(e, 0, sizeof(e));
    for (i = 0; i < MAX_SOUNDS && missing < 32; i++) {
        u32 size;

        snprintf(name, sizeof(name), "music/%03d.mid", i);
        if ((data[i] = read_file(dir, name, &size)) == NULL) {
            missing++;
            continue;
        }
        missing = 0;
        count = i + 1;
        if (size < 14 || memcmp(data[i], "MThd", 4) != 0) {
            error("is not a standard MIDI file", name);
            ok = 0;
            break;
        }
        e[i].data = data[i];
        e[i].size = size;
    }
    if (ok && count > 0) {
        wb_init(&file);
        pak_build(&file, e, count);
        ok = write_buffer(out_dir, "MUSIC.PAK", &file);
    }
    for (i = 0; i < MAX_SOUNDS; i++) {
        free(data[i]);
        data[i] = NULL;
    }
    return ok;
}

/* ---- bodies from OBJ files ------------------------------------------------- */

enum { OBJ_POINTS = 400, OBJ_FACES = 400, OBJ_MATERIALS = 32, OBJ_BONES = 32 };

struct obj_face {
    int n, idx[16], ramp, bone;
};

/* "# aitd bone <name> <parent> <x> <y> <z>": a bone, its parent by name
 * ("-" for the first one, the root) and its pivot in the file's
 * coordinates. */
struct obj_bone {
    char name[48];
    int parent;
    s16 pivot[3];
};

struct obj_material {
    char name[48];
    float kd[3];
    int has_kd;
};

/* The figures' ramps (kit.h) are the colours every room keeps. */
static int ramp_of(const char *name, const float *kd)
{
    static const struct {
        const char *word;
        int ramp;
    } words[] = {
        { "skin", KIT_SKIN }, { "face", KIT_SKIN }, { "shirt", KIT_SHIRT }, { "red", KIT_SHIRT },
        { "trouser", KIT_TROUSERS }, { "blue", KIT_TROUSERS }, { "cloth", KIT_TROUSERS },
        { "hair", KIT_HAIR }, { "wood", KIT_HAIR }, { "brown", KIT_HAIR }, { "dark", KIT_HAIR }
    };
    u8 pal[AITD_PALETTE_BYTES];
    size_t i;
    int r, best = KIT_TROUSERS;
    long best_d = 0x7fffffffL;

    for (i = 0; name != NULL && i < sizeof(words) / sizeof(words[0]); i++) {
        if (strstr(name, words[i].word) != NULL) {
            return words[i].ramp;
        }
    }
    if (kd == NULL) {
        return KIT_SKIN;
    }
    kit_palette(pal);
    for (r = KIT_SKIN; r <= KIT_HAIR; r++) {
        const u8 *c = pal + (KIT_RAMP_BASE + r * 16 + 12) * 3;
        long d = 0;
        int k;

        for (k = 0; k < 3; k++) {
            long diff = (long)(kd[k] * 63.0f) - c[k];

            d += diff * diff;
        }
        if (d < best_d) {
            best_d = d;
            best = r;
        }
    }
    return best;
}

static void read_mtl(const char *dir, const char *name, struct obj_material *m, int *count)
{
    u32 size;
    u8 *text = read_file(dir, name, &size);
    const char *p = (const char *)text;

    while (p != NULL && *p != '\0') {
        if (strncmp(p, "newmtl ", 7) == 0 && *count < OBJ_MATERIALS) {
            sscanf(p + 7, "%47s", m[*count].name);
            m[*count].has_kd = 0;
            (*count)++;
        } else if (strncmp(p, "Kd ", 3) == 0 && *count > 0) {
            struct obj_material *cur = &m[*count - 1];

            cur->has_kd = sscanf(p + 3, "%f %f %f", &cur->kd[0], &cur->kd[1], &cur->kd[2]) == 3;
        }
        p = strchr(p, '\n');
        p = p != NULL ? p + 1 : NULL;
    }
    free(text);
}

/* A polygon in a shade of its ramp, lit from above and the front, by its
 * points `pts` (the rest pose); `at` are the indices it writes. */
static void obj_face_write(struct wbuf *out, const s16 (*pts)[3], const struct obj_face *f,
                           const int *at)
{
    const s16 *a = pts[f->idx[0]], *c1 = pts[f->idx[1]], *c2 = pts[f->idx[2]];
    float u[3], v[3], n[3], len, light;
    int shade, k;

    for (k = 0; k < 3; k++) {
        u[k] = (float)(c1[k] - a[k]);
        v[k] = (float)(c2[k] - a[k]);
    }
    n[0] = u[1] * v[2] - u[2] * v[1];
    n[1] = u[2] * v[0] - u[0] * v[2];
    n[2] = u[0] * v[1] - u[1] * v[0];
    len = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    light = len > 0 ? (-n[1] * 0.8f - n[2] * 0.5f + n[0] * 0.3f) : 0;
    light = len > 0 ? light / (float)sqrt(len) : 0;
    shade = 9 + (int)(light * 5.0f);
    shade = shade < 3 ? 3 : shade > 15 ? 15 : shade;
    wb_u8(out, 1);                      /* polygon */
    wb_u8(out, (u8)f->n);
    wb_u8(out, 0);                      /* flat */
    wb_u8(out, (u8)(KIT_RAMP_BASE + f->ramp * 16 + shade));
    /* the file's front faces wind the other way on screen once y is down */
    for (k = f->n - 1; k >= 0; k--) {
        wb_u16(out, (u16)(at[k] * 6));
    }
}

static int obj_bone_line(const char *p, struct obj_bone *bones, int *count, float scale,
                         const char *name)
{
    char bone[48], parent[48], what[120];
    float x, y, z;
    int i;

    if (sscanf(p, "%47s %47s %f %f %f", bone, parent, &x, &y, &z) != 5) {
        error("has a bone line that is not \"# aitd bone <name> <parent> <x> <y> <z>\"", name);
        return 0;
    }
    if (*count == OBJ_BONES) {
        error("has more than 32 bones", name);
        return 0;
    }
    for (i = 0; i < *count && strcmp(bones[i].name, parent) != 0; i++) {
    }
    if (*count == 0 ? strcmp(parent, "-") != 0 : i == *count) {
        snprintf(what, sizeof(what), *count == 0 ? "has bone %s first, which needs the parent -"
                                                 : "has bone %s before its parent", bone);
        error(what, name);
        return 0;
    }
    snprintf(bones[*count].name, sizeof(bones[*count].name), "%s", bone);
    bones[*count].parent = *count == 0 ? -1 : i;
    bones[*count].pivot[0] = (s16)(x * scale);
    bones[*count].pivot[1] = (s16)(-y * scale);
    bones[*count].pivot[2] = (s16)(z * scale);
    if (*count == 0) {
        /* the engine turns the root about the object's position */
        bones[0].pivot[0] = bones[0].pivot[1] = bones[0].pivot[2] = 0;
    }
    (*count)++;
    return 1;
}

/* An animated body (the kit's figure is one, kit.c): each bone's points
 * relative to its pivot, its children's pivots first. A point belongs
 * to the bone of the first face that uses it; a face whose points are in
 * two bones stretches between them as they turn. */
static int obj_boned_body(struct wbuf *out, const char *name, const s16 (*pts)[3], int np,
                          const struct obj_face *faces, int nf, const struct obj_bone *bones,
                          int nb, const s16 *box)
{
    static int owner[OBJ_POINTS], index_of[OBJ_POINTS];
    static s16 local[OBJ_POINTS + OBJ_BONES + 1][3];
    int first[OBJ_BONES], count[OBJ_BONES], joint[OBJ_BONES];
    int i, k, b, c, total = 1;

    for (i = 0; i < np; i++) {
        owner[i] = -1;
    }
    for (i = 0; i < nf; i++) {
        for (k = 0; k < faces[i].n; k++) {
            if (owner[faces[i].idx[k]] < 0) {
                owner[faces[i].idx[k]] = faces[i].bone;
            }
        }
    }
    /* point 0: the root's pivot, the object's position */
    local[0][0] = local[0][1] = local[0][2] = 0;
    joint[0] = 0;
    for (b = 0; b < nb; b++) {
        first[b] = b == 0 ? 0 : total;
        for (c = 1; c < nb; c++) {
            if (bones[c].parent == b) {
                joint[c] = total;
                for (k = 0; k < 3; k++) {
                    local[total][k] = (s16)(bones[c].pivot[k] - bones[b].pivot[k]);
                }
                total++;
            }
        }
        for (i = 0; i < np; i++) {
            if (owner[i] == b) {
                if (total >= OBJ_POINTS) {
                    error("has more than 400 points with its bones' joints", name);
                    return 0;
                }
                index_of[i] = total;
                for (k = 0; k < 3; k++) {
                    local[total][k] = (s16)(pts[i][k] - bones[b].pivot[k]);
                }
                total++;
            }
        }
        count[b] = total - first[b];
    }
    wb_u16(out, 3);                     /* sorted, animated */
    for (k = 0; k < 6; k++) {
        wb_u16(out, (u16)box[k]);
    }
    wb_u16(out, 8);                     /* the animation state */
    for (i = 0; i < 8; i++) {
        wb_u8(out, 0);
    }
    wb_u16(out, (u16)total);
    for (i = 0; i < total; i++) {
        for (k = 0; k < 3; k++) {
            wb_u16(out, (u16)local[i][k]);
        }
    }
    wb_u16(out, (u16)nb);
    for (b = 0; b < nb; b++) {
        wb_u16(out, (u16)(b * 16));
    }
    for (b = 0; b < nb; b++) {
        wb_u16(out, (u16)(first[b] * 6));
        wb_u16(out, (u16)count[b]);
        wb_u16(out, (u16)(joint[b] * 6));
        wb_u8(out, bones[b].parent < 0 ? 0xff : (u8)bones[b].parent);
        wb_u8(out, (u8)b);
        for (i = 0; i < 4; i++) {
            wb_u16(out, 0);             /* rotate, no angles */
        }
    }
    wb_u16(out, (u16)nf);
    for (i = 0; i < nf; i++) {
        int at[16];

        for (k = 0; k < faces[i].n; k++) {
            at[k] = index_of[faces[i].idx[k]];
        }
        obj_face_write(out, pts, &faces[i], at);
    }
    return 1;
}

/* bodies/NNN.obj: points ("v x y z"), polygons ("f a b c ...", 1 based,
 * negative from the end, "a/t/n" taken as a) and materials ("usemtl",
 * the colours of "mtllib"). y points up in the file and down in the
 * game; "# aitd scale <n>" sets the units a file unit makes (1000: a
 * metre in the file is a figure's 1000). A static body, its polygons
 * shaded in the figures' colours by the way they face. */
int project_obj_body(const char *dir, const char *name, struct wbuf *out)
{
    static s16 pts[OBJ_POINTS][3];
    static struct obj_face faces[OBJ_FACES];
    static struct obj_material mats[OBJ_MATERIALS];
    static struct obj_bone bones[OBJ_BONES];
    u32 size;
    u8 *text = read_file(dir, name, &size);
    const char *p = (const char *)text;
    int np = 0, nf = 0, nm = 0, nb = 0, bone = 0, ramp = KIT_SKIN, i, k;
    char group[48] = "";
    float scale = 1000.0f;
    s16 b[6] = { 32767, -32767, 32767, -32767, 32767, -32767 };

    if (text == NULL) {
        error("cannot be read", name);
        return 0;
    }
    while (p != NULL && *p != '\0') {
        float x, y, z;

        if (sscanf(p, "# aitd scale %f", &x) == 1) {
            scale = x;
        } else if (strncmp(p, "# aitd bone ", 12) == 0) {
            if (!obj_bone_line(p + 12, bones, &nb, scale, name)) {
                free(text);
                return 0;
            }
        } else if ((p[0] == 'g' || p[0] == 'o') && p[1] == ' ') {
            group[0] = '\0';
            sscanf(p + 2, "%47s", group);
            bone = -1;          /* found once the faces need it */
        } else if (strncmp(p, "mtllib ", 7) == 0) {
            char lib[200], path[260];
            const char *slash = strrchr(name, '/');

            sscanf(p + 7, "%199s", lib);
            snprintf(path, sizeof(path), "%.*s%s", slash != NULL ? (int)(slash - name + 1) : 0, name,
                     lib);
            read_mtl(dir, path, mats, &nm);
        } else if (strncmp(p, "usemtl ", 7) == 0) {
            char m[48];

            sscanf(p + 7, "%47s", m);
            ramp = ramp_of(m, NULL);
            for (i = 0; i < nm; i++) {
                if (strcmp(mats[i].name, m) == 0 && mats[i].has_kd) {
                    ramp = ramp_of(NULL, mats[i].kd);
                }
            }
            /* a name that says what it is wins over the colour */
            if (ramp_of(m, NULL) != KIT_SKIN || strstr(m, "skin") != NULL) {
                ramp = ramp_of(m, NULL);
            }
        } else if (p[0] == 'v' && p[1] == ' ' && sscanf(p + 2, "%f %f %f", &x, &y, &z) == 3) {
            if (np == OBJ_POINTS) {
                error("has more than 400 points", name);
                free(text);
                return 0;
            }
            pts[np][0] = (s16)(x * scale);
            pts[np][1] = (s16)(-y * scale);
            pts[np][2] = (s16)(z * scale);
            np++;
        } else if (p[0] == 'f' && p[1] == ' ') {
            const char *q = p + 2;
            int n = 0;

            if (nf == OBJ_FACES) {
                error("has more than 400 faces", name);
                free(text);
                return 0;
            }
            while (n < 16) {
                char *end;
                long v = strtol(q, &end, 10);

                if (end == q) {
                    break;
                }
                faces[nf].idx[n++] = (int)(v < 0 ? np + v : v - 1);
                q = end;
                while (*q != '\0' && *q != ' ' && *q != '\t' && *q != '\n' && *q != '\r') {
                    q++;            /* the /t/n part */
                }
            }
            if (n >= 3) {
                if (bone < 0) {
                    for (bone = 0; bone < nb && strcmp(bones[bone].name, group) != 0; bone++) {
                    }
                    if (bone == nb && nb > 0) {
                        char what[100];

                        snprintf(what, sizeof(what), "has faces in group %s, which no bone is", group);
                        error(what, name);
                        free(text);
                        return 0;
                    }
                }
                faces[nf].n = n;
                faces[nf].ramp = ramp;
                faces[nf].bone = bone < nb ? bone : 0;
                nf++;
            }
        }
        p = strchr(p, '\n');
        p = p != NULL ? p + 1 : NULL;
    }
    free(text);
    if (np == 0 || nf == 0) {
        error("has no points or no faces", name);
        return 0;
    }
    for (i = 0; i < nf; i++) {
        for (k = 0; k < faces[i].n; k++) {
            if (faces[i].idx[k] < 0 || faces[i].idx[k] >= np) {
                error("has a face with a point it does not have", name);
                return 0;
            }
        }
    }
    for (i = 0; i < np; i++) {
        for (k = 0; k < 3; k++) {
            b[k * 2] = pts[i][k] < b[k * 2] ? pts[i][k] : b[k * 2];
            b[k * 2 + 1] = pts[i][k] > b[k * 2 + 1] ? pts[i][k] : b[k * 2 + 1];
        }
    }
    if (nb > 0) {
        return obj_boned_body(out, name, (const s16 (*)[3])pts, np, faces, nf, bones, nb, b);
    }
    wb_u16(out, 1);                     /* sorted, static */
    for (k = 0; k < 6; k++) {
        wb_u16(out, (u16)b[k]);
    }
    wb_u16(out, 0);                     /* no extra block */
    wb_u16(out, (u16)np);
    for (i = 0; i < np; i++) {
        for (k = 0; k < 3; k++) {
            wb_u16(out, (u16)pts[i][k]);
        }
    }
    wb_u16(out, (u16)nf);
    for (i = 0; i < nf; i++) {
        int at[16];

        for (k = 0; k < faces[i].n; k++) {
            at[k] = faces[i].idx[k];
        }
        obj_face_write(out, (const s16 (*)[3])pts, &faces[i], at);
    }
    return 1;
}

/* bodies/NNN.obj or bodies/NNN.body as LISTBODY.PAK entry NNN. */
static int pack_bodies(const char *dir, const char *out_dir)
{
    static struct wbuf bodies[MAX_ENTRIES];
    static struct wr_entry e[MAX_ENTRIES];
    int count = 0, i, ok = 1, missing = 0;
    char name[64];
    struct wbuf file;

    memset(e, 0, sizeof(e));
    for (i = 0; i < MAX_ENTRIES && missing < 32 && ok; i++) {
        u32 size;
        u8 *data;

        wb_init(&bodies[i]);
        snprintf(name, sizeof(name), "bodies/%03d.obj", i);
        if ((data = read_file(dir, name, &size)) != NULL) {
            free(data);
            ok = project_obj_body(dir, name, &bodies[i]);
        } else {
            snprintf(name, sizeof(name), "bodies/%03d.body", i);
            if ((data = read_file(dir, name, &size)) == NULL) {
                missing++;
                continue;
            }
            wb_bytes(&bodies[i], data, size);
            free(data);
        }
        missing = 0;
        count = i + 1;
        e[i].data = bodies[i].data;
        e[i].size = (u32)bodies[i].size;
    }
    if (ok) {
        wb_init(&file);
        pak_build(&file, e, count > 0 ? count : 0);
        ok = count == 0 || write_buffer(out_dir, "LISTBODY.PAK", &file);
    }
    for (i = 0; i < MAX_ENTRIES; i++) {
        wb_free(&bodies[i]);
    }
    return ok;
}

typedef int (*assembler)(const char *text, struct wbuf *out, char *error, size_t error_size);

static int pack_numbered(const char *dir, const char *out_dir, const char *folder,
                         const char *ext, const char *pak, assembler assemble)
{
    static u8 *data[MAX_ENTRIES];
    static struct wr_entry e[MAX_ENTRIES];
    int count = 0, i, ok = 1, missing = 0;
    char name[64];

    memset(e, 0, sizeof(e));
    for (i = 0; i < MAX_ENTRIES && missing < 32; i++) {
        u32 size = 0;

        snprintf(name, sizeof(name), "%s/%03d.%s", folder, i, ext);
        data[i] = read_file(dir, name, &size);
        if (data[i] == NULL) {
            missing++;
            continue;
        }
        missing = 0;
        count = i + 1;
        if (assemble != NULL) {
            struct wbuf b;
            char why[128];

            wb_init(&b);
            if (!assemble((const char *)data[i], &b, why, sizeof(why))) {
                snprintf(s_error, sizeof(s_error), "%s: %s", name, why);
                wb_free(&b);
                ok = 0;
                break;
            }
            free(data[i]);
            data[i] = b.data;
            size = (u32)b.size;
        }
        e[i].data = data[i];
        e[i].size = size;
    }
    if (ok) {
        struct wbuf file;

        if (count == 0) {
            static const u8 end[2] = { 2, 0 };  /* a track's END, or nothing */

            e[0].data = end;
            e[0].size = 2;
            count = 1;
        }
        wb_init(&file);
        pak_build(&file, e, count);
        ok = write_buffer(out_dir, pak, &file);
    }
    for (i = 0; i < MAX_ENTRIES; i++) {
        free(data[i]);
        data[i] = NULL;
    }
    return ok;
}

/* font.png: 16 columns and 14 rows of glyphs, characters 32 to 255 in
 * rows, a glyph's size the picture's over 16 and 14; lit where bright. */
int project_font_load(const char *dir, u8 *cells, int *cw, int *ch)
{
    u32 size;
    u8 *file = read_file(dir, "font.png", &size), *rgb;
    const char *why;
    int w, h, c, x, y;

    if (file == NULL) {
        kit_font_cells(cells);
        *cw = *ch = 8;
        return 0;
    }
    rgb = png_decode(file, size, &w, &h, &why);
    free(file);
    if (rgb == NULL) {
        error(why, "font.png");
        return -1;
    }
    *cw = w / 16;
    *ch = h / 14;
    if (*cw < 1 || *ch < 1 || *cw > PROJECT_GLYPH || *ch > PROJECT_GLYPH) {
        free(rgb);
        error("is not 16 x 14 glyphs of 1 to 16 pixels", "font.png");
        return -1;
    }
    for (c = 0; c < KIT_FONT_CHARS; c++) {
        for (y = 0; y < *ch; y++) {
            for (x = 0; x < *cw; x++) {
                const u8 *px = rgb + ((size_t)((c / 16) * *ch + y) * w + (size_t)((c % 16) * *cw + x)) * 3;

                cells[(c * *ch + y) * *cw + x] = (u8)(px[0] + px[1] + px[2] > 3 * 127);
            }
        }
    }
    free(rgb);
    return 1;
}

int project_font_save(const char *dir, const u8 *cells, int cw, int ch)
{
    int w = 16 * cw, h = 14 * ch, c, x, y;
    u8 *rgb = calloc((size_t)w * h * 3, 1);
    struct wbuf b;

    if (rgb == NULL) {
        error("out of memory", "font.png");
        return 0;
    }
    for (c = 0; c < KIT_FONT_CHARS; c++) {
        for (y = 0; y < ch; y++) {
            for (x = 0; x < cw; x++) {
                if (cells[(c * ch + y) * cw + x]) {
                    memset(rgb + ((size_t)((c / 16) * ch + y) * w + (size_t)((c % 16) * cw + x)) * 3,
                           255, 3);
                }
            }
        }
    }
    wb_init(&b);
    png_encode(&b, rgb, w, h);
    free(rgb);
    return write_buffer(dir, "font.png", &b);
}

static int pack_resources(const char *dir, const char *out_dir)
{
    enum { ENTRIES = ITD_RESS_SAVE_SCREEN + 1 };
    static struct wr_entry e[ENTRIES];
    static u8 menu[64000 + AITD_PALETTE_BYTES];
    static u8 cells[KIT_FONT_CHARS * PROJECT_GLYPH * PROJECT_GLYPH];
    struct wbuf font, frame, file;
    static const u8 one = 0;
    int i, ok, cw, ch;

    if (project_font_load(dir, cells, &cw, &ch) < 0) {
        return 0;
    }
    wb_init(&font);
    kit_font_build(&font, cells, cw, ch);
    if (font.failed) {
        error("has glyphs too wide to fit the font", "font.png");
        wb_free(&font);
        return 0;
    }
    for (i = 0; i < ENTRIES; i++) {
        e[i].data = &one;               /* nothing yet: the interface's art */
        e[i].size = 1;
    }
    e[1].data = font.data;              /* the font, profile font_entry */
    e[1].size = (u32)font.size;
    /* the window frames, the title menu's and the inventory's (frame.c) */
    wb_init(&frame);
    kit_frame_bank(&frame);
    e[0].data = frame.data;
    e[0].size = (u32)frame.size;
    /* the in-game menu's screen, and the save screen's (picture.c) */
    kit_menu_picture(menu, menu + 64000);
    e[ITD_RESS_ESCAPE_MENU].data = menu;
    e[ITD_RESS_ESCAPE_MENU].size = sizeof(menu);
    e[ITD_RESS_SAVE_SCREEN].data = menu;
    e[ITD_RESS_SAVE_SCREEN].size = sizeof(menu);
    wb_init(&file);
    pak_build(&file, e, ENTRIES);
    ok = write_buffer(out_dir, "ITD_RESS.PAK", &file);
    wb_free(&file);
    wb_free(&frame);
    wb_free(&font);
    return ok;
}

int project_pack(const char *dir)
{
    char out_dir[1100];
    u8 *ini, *texts;
    u32 size;
    struct wbuf b;
    struct wr_entry e;
    int floor, any = 0, r;
    u16 defines[70];
    s16 vars[256];

    pak_cache_flush();          /* the files are written again below */

    s_error[0] = '\0';
    if ((ini = read_file(dir, "project.ini", &size)) == NULL) {
        error("is missing", "project.ini");
        return 0;
    }
    path_of(out_dir, sizeof(out_dir), dir, "build");
    platform_make_dir(out_dir);
    {
        /* the project's own settings, and where its sources are */
        /* realpath writes up to PATH_MAX (4096 on Linux and Android). */
        char full[4096], line[4200];
        struct wbuf b2;

#if defined(_WIN32) || defined(__WATCOMC__)
        if (_fullpath(full, dir, sizeof(full)) == NULL) {
#else
        if (realpath(dir, full) == NULL) {
#endif
            snprintf(full, sizeof(full), "%s", dir);
        }
        wb_init(&b2);
        wb_bytes(&b2, ini, size);
        snprintf(line, sizeof(line), "%sproject_dir=%s\n",
                 size > 0 && ini[size - 1] != '\n' ? "\n" : "", full);
        wb_bytes(&b2, line, strlen(line));
        free(ini);
        if (!write_buffer(out_dir, "PROJECT.INI", &b2)) {
            return 0;
        }
    }

    for (floor = 0; floor < 100; floor++) {
        r = pack_floor(dir, out_dir, floor);
        if (r == 0) {
            return 0;
        }
        any |= r > 0;
    }
    if (!any) {
        error("is missing", "floor00.txt");
        return 0;
    }
    if (!pack_objects(dir, out_dir)
        || !pack_numbered(dir, out_dir, "life", "life", "LISTLIFE.PAK", life_assemble)
        || !pack_bodies(dir, out_dir)
        || !pack_numbered(dir, out_dir, "anims", "anim", "LISTANIM.PAK", NULL)
        || !pack_numbered(dir, out_dir, "tracks", "track", "LISTTRAK.PAK", track_assemble)
        || !pack_resources(dir, out_dir)
        || !pack_sounds(dir, out_dir)
        || !pack_music(dir, out_dir)) {
        return 0;
    }
    if ((texts = read_file(dir, "texts.txt", &size)) == NULL) {
        error("is missing", "texts.txt");
        return 0;
    }
    e.data = texts;
    e.size = size;
    e.tail = NULL;
    e.tail_size = 0;
    wb_init(&b);
    pak_build(&b, &e, 1);
    free(texts);
    if (!write_buffer(out_dir, "TEXTES.PAK", &b)) {
        return 0;
    }
    memset(defines, 0, sizeof(defines));
    memset(vars, 0, sizeof(vars));
    wb_init(&b);
    defines_build(&b, defines, 70);
    if (!write_buffer(out_dir, "DEFINES.ITD", &b)) {
        return 0;
    }
    wb_init(&b);
    vars_build(&b, vars, 256);
    if (!write_buffer(out_dir, "VARS.ITD", &b)) {
        return 0;
    }
    return 1;
}

/* ---- reading PROJECT.INI at start-up (game.c) ---------------------------- */

int project_settings_of(const char *dir, char *name, size_t name_size, int *start_floor,
                        int *start_room)
{
    u32 size;
    u8 *text = read_file(dir, "project.ini", &size);
    const char *p;

    if (text == NULL) {
        return 0;
    }
    *start_floor = ini_int((const char *)text, "start_floor", 0);
    *start_room = ini_int((const char *)text, "start_room", 0);
    snprintf(name, name_size, "New Game");
    p = strstr((const char *)text, "name=");
    if (p != NULL) {
        size_t k = 0;

        p += 5;
        while (p[k] != '\0' && p[k] != '\r' && p[k] != '\n' && k + 1 < name_size) {
            name[k] = p[k];
            k++;
        }
        name[k] = '\0';
    }
    free(text);
    return 1;
}

int project_settings(char *name, size_t name_size, int *start_floor, int *start_room)
{
    char path[1024];
    FILE *f;
    char text[4096];
    size_t n;
    const char *p;

    if (!platform_resolve_path("PROJECT.INI", path, sizeof(path)) || (f = fopen(path, "rb")) == NULL) {
        return 0;
    }
    n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = '\0';
    *start_floor = ini_int(text, "start_floor", 0);
    *start_room = ini_int(text, "start_room", 0);
    snprintf(name, name_size, "New Game");
    p = strstr(text, "name=");
    if (p != NULL && (p == text || p[-1] == '\n')) {
        size_t k = 0;

        p += 5;
        while (p[k] != '\0' && p[k] != '\r' && p[k] != '\n' && k + 1 < name_size) {
            name[k] = p[k];
            k++;
        }
        name[k] = '\0';
    }
    return 1;
}

int project_preview(const char *dir, int floor, const struct project_floor *f, int c,
                    u8 *pixels, u8 *palette, int draft)
{
    static struct masks m;
    int v, z, own = 0;

    s_error[0] = '\0';
    background(pixels, f, c, &m);
    kit_palette(palette);
    for (v = 0; v < PROJECT_ROOMS; v++) {
        for (z = 0; z < m.count[v]; z++) {
            wb_free(&m.mask[v][z]);
        }
    }
    if (!draft) {
        own = own_picture(dir, floor, c, pixels, palette);
    }
    return own;
}

int project_box_pixels(const struct project_floor *f, int c, int room, int box, u8 *bits)
{
    static u8 pixels[64000];
    static struct masks m;
    int i, v, z, id = -1, any = 0;

    background(pixels, f, c, &m);
    for (v = 0; v < PROJECT_ROOMS; v++) {
        for (z = 0; z < m.count[v]; z++) {
            wb_free(&m.mask[v][z]);
        }
    }
    for (i = 0; i < s_owner_boxes; i++) {
        if (f->cameras[c].views[s_view_of[i]] == room && s_box_of[i] == box) {
            id = i;
        }
    }
    for (i = 0; i < 64000; i++) {
        bits[i] = (u8)(id >= 0 && s_owner[i] == id);
        any |= bits[i];
    }
    return any;
}

void project_mask_name(char *out, size_t size, int floor, int c, int k)
{
    snprintf(out, size, "backgrounds/%02d_%02d_m%d.png", floor, c, k);
}

int project_mask_load(const char *dir, int floor, int c, int k, u8 *bits)
{
    char name[64];
    u32 size;
    u8 *file, *rgb;
    const char *why;
    int w, h, x, y;

    memset(bits, 0, 64000);
    project_mask_name(name, sizeof(name), floor, c, k);
    if (dir == NULL || (file = read_file(dir, name, &size)) == NULL) {
        return 0;
    }
    rgb = png_decode(file, size, &w, &h, &why);
    free(file);
    if (rgb == NULL) {
        error(why, name);
        return -1;
    }
    for (y = 0; y < 200; y++) {
        for (x = 0; x < 320; x++) {
            const u8 *p = rgb + ((size_t)(y * h / 200) * w + x * w / 320) * 3;

            bits[y * 320 + x] = (u8)(p[0] + p[1] + p[2] > 3 * 127);
        }
    }
    free(rgb);
    return 1;
}

int project_mask_save(const char *dir, int floor, int c, int k, const u8 *bits)
{
    static u8 rgb[64000 * 3];
    char name[64], sub[1100];
    struct wbuf b;
    int i;

    for (i = 0; i < 64000; i++) {
        rgb[i * 3] = rgb[i * 3 + 1] = rgb[i * 3 + 2] = bits[i] ? 255 : 0;
    }
    path_of(sub, sizeof(sub), dir, "backgrounds");
    platform_make_dir(sub);
    project_mask_name(name, sizeof(name), floor, c, k);
    wb_init(&b);
    png_encode(&b, rgb, 320, 200);
    return write_buffer(dir, name, &b);
}

/* The camera's painted masks, after the boxes' own, in the views of their
 * rooms; zones from the room's units to tenths. */
static int painted_masks(const char *dir, int floor, const struct project_floor *f, int c,
                         struct masks *m)
{
    static u8 bits[64000], owner[64000];
    int k, v, i;

    for (k = 0; k < f->cameras[c].mask_count; k++) {
        const s16 *z = f->cameras[c].masks[k].zone;
        char name[64];

        for (v = 0; v < f->cameras[c].view_count
                    && f->cameras[c].views[v] != f->cameras[c].masks[k].room; v++) {
        }
        project_mask_name(name, sizeof(name), floor, c, k);
        if (v == f->cameras[c].view_count) {
            error("is for a room its camera does not show", name);
            return 0;
        }
        if (project_mask_load(dir, floor, c, k, bits) < 0) {
            return 0;
        }
        if (m->count[v] >= MAX_MASKS) {
            error("is one mask too many for its room", name);
            return 0;
        }
        for (i = 0; i < 64000; i++) {
            owner[i] = bits[i] ? 0 : 255;
        }
        wb_init(&m->mask[v][m->count[v]]);
        if (!kit_mask(&m->mask[v][m->count[v]], owner, 0)) {
            wb_free(&m->mask[v][m->count[v]]);
            continue;                   /* nothing painted yet */
        }
        m->zone[v][m->count[v]][0] = (s16)(z[0] / 10);
        m->zone[v][m->count[v]][1] = (s16)(z[1] / 10);
        m->zone[v][m->count[v]][2] = (s16)(z[2] / 10);
        m->zone[v][m->count[v]][3] = (s16)(z[3] / 10);
        m->count[v]++;
    }
    return 1;
}

int project_export_draft(const char *dir, int floor, const struct project_floor *f, int c)
{
    static u8 pixels[64000], rgb[64000 * 3];
    u8 palette[AITD_PALETTE_BYTES];
    char name[64], sub[1100];
    struct wbuf b;
    int i;

    project_preview(dir, floor, f, c, pixels, palette, 1);
    for (i = 0; i < 64000; i++) {
        int k;

        for (k = 0; k < 3; k++) {
            rgb[i * 3 + k] = (u8)(palette[pixels[i] * 3 + k] * 255 / 63);
        }
    }
    path_of(sub, sizeof(sub), dir, "backgrounds");
    platform_make_dir(sub);
    picture_name(name, sizeof(name), floor, c, 1);
    wb_init(&b);
    png_encode(&b, rgb, 320, 200);
    return write_buffer(dir, name, &b);
}
