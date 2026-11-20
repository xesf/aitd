/*
 * project_check.c - a project's sources checked without building them
 * (--stage=project-check, the editor's Check viewer, make check).
 *
 * Errors are what makes the game fail or the pack step stop: a script or
 * track that does not assemble, an object or a script that names a body,
 * an animation, a script, a track, a text, a sound, a music, a floor or a
 * room the project does not have, a start room that is not there or no
 * camera shows. Warnings are what may be meant: a room no room link
 * leads to from the start room (a script can still move the player
 * there), a room no camera shows.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "body.h"
#include "platform.h"
#include "world.h"
#include "editor/project.h"
#include "editor/writer.h"

enum { MAX_N = 1024, MAX_FLOORS = 100 };

struct check {
    const char *dir;
    void (*report)(int error, const char *where, const char *what, void *user);
    void *user;
    int errors, warnings;
    u8 has_life[MAX_N], has_track[MAX_N], has_body[MAX_N], has_anim[MAX_N];
    u8 has_sound[MAX_N], has_music[MAX_N];
    s16 body_bones[MAX_N], anim_bones[MAX_N];     /* -1: not known; 0: a static body */
    s16 script_body[MAX_N];             /* the body of an object running it, or -1 */
    int texts[MAX_N * 4], text_count;
    int floor_rooms[MAX_FLOORS];        /* -1: no such floor */
};

static void say(struct check *c, int error, const char *where, const char *fmt, int a, int b)
{
    char what[160];

    snprintf(what, sizeof(what), fmt, a, b);
    if (error) {
        c->errors++;
    } else {
        c->warnings++;
    }
    c->report(error, where, what, c->user);
}

static void say_text(struct check *c, int error, const char *where, const char *what)
{
    if (error) {
        c->errors++;
    } else {
        c->warnings++;
    }
    c->report(error, where, what, c->user);
}

static int exists(const char *dir, const char *name)
{
    char path[1200];
    FILE *f;

    snprintf(path, sizeof(path), "%s/%s", dir, name);
    if ((f = fopen(path, "rb")) == NULL) {
        return 0;
    }
    fclose(f);
    return 1;
}

static char *read_text(const char *dir, const char *name)
{
    char path[1200];
    FILE *f;
    long n;
    char *text;

    snprintf(path, sizeof(path), "%s/%s", dir, name);
    if ((f = fopen(path, "rb")) == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = malloc((size_t)n + 1);
    if (text != NULL && fread(text, 1, (size_t)n, f) == (size_t)n) {
        text[n] = '\0';
    } else {
        free(text);
        text = NULL;
    }
    fclose(f);
    return text;
}

static void inventory(struct check *c)
{
    struct wr_text_table t;
    char name[64];
    int i;

    for (i = 0; i < MAX_N; i++) {
        snprintf(name, sizeof(name), "life/%03d.life", i);
        c->has_life[i] = (u8)exists(c->dir, name);
        snprintf(name, sizeof(name), "tracks/%03d.track", i);
        c->has_track[i] = (u8)exists(c->dir, name);
        snprintf(name, sizeof(name), "bodies/%03d.body", i);
        c->has_body[i] = (u8)exists(c->dir, name);
        snprintf(name, sizeof(name), "bodies/%03d.obj", i);
        c->has_body[i] = (u8)(c->has_body[i] || exists(c->dir, name));
        snprintf(name, sizeof(name), "anims/%03d.anim", i);
        c->has_anim[i] = (u8)exists(c->dir, name);
        snprintf(name, sizeof(name), "sounds/%03d.wav", i);
        c->has_sound[i] = (u8)exists(c->dir, name);
        snprintf(name, sizeof(name), "music/%03d.mid", i);
        c->has_music[i] = (u8)exists(c->dir, name);
    }
    c->text_count = 0;
    if (project_texts_load(c->dir, &t)) {
        for (i = 0; i < t.count && c->text_count < MAX_N * 4; i++) {
            c->texts[c->text_count++] = t.records[i].id;
        }
        text_table_release(&t);
    } else {
        say(c, 1, "texts.txt", "does not read", 0, 0);
    }
}

static int has_text(const struct check *c, int id)
{
    int i;

    for (i = 0; i < c->text_count; i++) {
        if (c->texts[i] == id) {
            return 1;
        }
    }
    return 0;
}

/* The texts the menus and the inventory show: the title menu (menu_styles.c),
 * the in-game menu (escape.c, aitd.h TEXT_ID_*) and the inventory's
 * actions (inventory.c, 23 + the action's bit). */
static void menu_texts(struct check *c)
{
    static const struct {
        int first, last;
        const char *where;
    } ranges[] = {
        { 11, 13, "the title menu" },
        { 23, 33, "the inventory (an action's name)" },
        { 41, 50, "the in-game menu (Escape)" },
        { 53, 53, "the in-game menu (Escape)" }
    };
    size_t i;
    int id;

    for (i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
        for (id = ranges[i].first; id <= ranges[i].last; id++) {
            if (!has_text(c, id)) {
                char what[120];

                snprintf(what, sizeof(what), "has no text %%d, which %s shows", ranges[i].where);
                say(c, 0, "texts.txt", what, id, 0);
            }
        }
    }
}

static int in(const u8 *set, int n)
{
    return n >= 0 && n < MAX_N && set[n];
}

/* ---- the floors -------------------------------------------------------- */

static void floors(struct check *c, int start_floor, int start_room)
{
    static struct project_floor f;
    char name[64];
    int fl, r, cam, v;

    for (fl = 0; fl < MAX_FLOORS; fl++) {
        u8 reached[PROJECT_ROOMS], shown[PROJECT_ROOMS];
        int stack[PROJECT_ROOMS], top = 0, i;

        c->floor_rooms[fl] = -1;
        snprintf(name, sizeof(name), "floor%02d.txt", fl);
        if (!exists(c->dir, name)) {
            continue;
        }
        if (!project_floor_load(c->dir, fl, &f)) {
            say(c, 1, name, "does not read", 0, 0);
            continue;
        }
        c->floor_rooms[fl] = f.room_count;
        memset(shown, 0, sizeof(shown));
        for (cam = 0; cam < f.camera_count; cam++) {
            for (v = 0; v < f.cameras[cam].view_count; v++) {
                int room = f.cameras[cam].views[v];

                if (room < 0 || room >= f.room_count) {
                    say(c, 1, name, "camera %d shows room %d, which the floor has not", cam, room);
                } else {
                    shown[room] = 1;
                }
            }
            for (v = 0; v < f.cameras[cam].mask_count; v++) {
                int room = f.cameras[cam].masks[v].room;

                for (i = 0; i < f.cameras[cam].view_count && f.cameras[cam].views[i] != room; i++) {
                }
                if (i == f.cameras[cam].view_count) {
                    say(c, 1, name, "a mask of camera %d is for room %d, which it does not show",
                        cam, room);
                }
            }
        }
        for (r = 0; r < f.room_count; r++) {
            if (!shown[r]) {
                say(c, fl == start_floor && r == start_room, name,
                    "no camera shows room %d", r, 0);
            }
            for (i = 0; i < f.rooms[r].zone_count; i++) {
                const struct wr_box *z = &f.rooms[r].zones[i];

                if (z->type == ZONE_ROOM_LINK && (z->param < 0 || z->param >= f.room_count)) {
                    say(c, 1, name, "a room link of room %d leads to room %d, which the floor has not",
                        r, z->param);
                }
            }
        }
        /* rooms the start room's links lead to */
        if (fl != start_floor) {
            continue;
        }
        if (start_room < 0 || start_room >= f.room_count) {
            say(c, 1, "project.ini", "the start room %d is not on floor %d", start_room, fl);
            continue;
        }
        memset(reached, 0, sizeof(reached));
        reached[start_room] = 1;
        stack[top++] = start_room;
        while (top > 0) {
            r = stack[--top];
            for (i = 0; i < f.rooms[r].zone_count; i++) {
                const struct wr_box *z = &f.rooms[r].zones[i];

                if (z->type == ZONE_ROOM_LINK && z->param >= 0 && z->param < f.room_count
                    && !reached[z->param]) {
                    reached[z->param] = 1;
                    stack[top++] = z->param;
                }
            }
        }
        for (r = 0; r < f.room_count; r++) {
            if (!reached[r]) {
                say(c, 0, name, "no room link leads to room %d from the start room", r, 0);
            }
        }
    }
    if (start_floor < 0 || start_floor >= MAX_FLOORS || c->floor_rooms[start_floor] < 0) {
        say(c, 1, "project.ini", "the start floor %d is not there", start_floor, 0);
    }
}

static void place(struct check *c, const char *where, int floor, int room)
{
    if (floor < 0) {
        return;
    }
    if (floor >= MAX_FLOORS || c->floor_rooms[floor] < 0) {
        say(c, 1, where, "is on floor %d, which the project has not", floor, 0);
    } else if (room < 0 || room >= c->floor_rooms[floor]) {
        say(c, 1, where, "is in room %d of floor %d, which the floor has not", room, floor);
    }
}

/* ---- bodies and animations ---------------------------------------------- */

static u8 *read_whole(const char *dir, const char *name, u32 *size)
{
    char path[1200];
    FILE *f;
    long n;
    u8 *data;

    snprintf(path, sizeof(path), "%s/%s", dir, name);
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

/* Each body's bones (an OBJ file is imported as the pack step does, so
 * one that does not import is an error here) and each animation's. */
static void bones(struct check *c)
{
    char name[64];
    struct body info;
    struct wbuf b;
    u32 size;
    u8 *data;
    int i;

    for (i = 0; i < MAX_N; i++) {
        c->body_bones[i] = c->anim_bones[i] = -1;
        if (c->has_body[i]) {
            data = NULL;
            snprintf(name, sizeof(name), "bodies/%03d.obj", i);
            if (exists(c->dir, name)) {
                wb_init(&b);
                if (project_obj_body(c->dir, name, &b)) {
                    data = b.data;
                    size = (u32)b.size;
                } else {
                    /* project_error() is "name: what" */
                    const char *what = project_error();
                    size_t n = strlen(name);

                    say_text(c, 1, name, strncmp(what, name, n) == 0 && what[n] == ':'
                                         ? what + n + 2 : what);
                    wb_free(&b);
                }
            } else {
                snprintf(name, sizeof(name), "bodies/%03d.body", i);
                data = read_whole(c->dir, name, &size);
            }
            if (data != NULL && body_parse(data, size, &info)) {
                c->body_bones[i] = (s16)((info.flags & 2) ? info.bone_count : 0);
            }
            free(data);
        }
        if (c->has_anim[i]) {
            snprintf(name, sizeof(name), "anims/%03d.anim", i);
            if ((data = read_whole(c->dir, name, &size)) != NULL && size >= 4) {
                c->anim_bones[i] = (s16)(data[2] | data[3] << 8);
            }
            free(data);
        }
    }
}

/* ---- the objects -------------------------------------------------------- */

static void objects(struct check *c)
{
    static struct world_object o[MAX_N];
    int n = project_objects_load(c->dir, o, MAX_N), i;
    char where[48];

    for (i = 0; i < MAX_N; i++) {
        c->script_body[i] = -1;
    }
    if (n < 0) {
        say(c, 1, "objects.txt", "does not read", 0, 0);
        return;
    }
    for (i = 0; i < n; i++) {
        snprintf(where, sizeof(where), "object %d", i);
        if (o[i].body >= 0 && !in(c->has_body, o[i].body)) {
            say(c, 1, where, "has body %d, which bodies/ has not", o[i].body, 0);
        }
        if (o[i].anim >= 0 && !in(c->has_anim, o[i].anim)) {
            say(c, 1, where, "has animation %d, which anims/ has not", o[i].anim, 0);
        } else if (o[i].anim >= 0 && o[i].body >= 0 && in(c->has_body, o[i].body)
                   && c->body_bones[o[i].body] > 0 && c->anim_bones[o[i].anim] >= 0
                   && c->anim_bones[o[i].anim] != c->body_bones[o[i].body]) {
            char what[120];

            snprintf(what, sizeof(what), "has animation %d, of %d bones, for body %d, of %d",
                     o[i].anim, c->anim_bones[o[i].anim], o[i].body, c->body_bones[o[i].body]);
            say_text(c, 1, where, what);
        }
        if (o[i].life >= 0 && o[i].life < MAX_N && o[i].body >= 0 && o[i].body < MAX_N
            && c->script_body[o[i].life] < 0) {
            c->script_body[o[i].life] = (s16)o[i].body;
        }
        if (o[i].life >= 0 && !in(c->has_life, o[i].life)) {
            say(c, 1, where, "runs script %d, which life/ has not", o[i].life, 0);
        }
        if (o[i].field_24 >= 0 && !in(c->has_life, o[i].field_24)) {
            say(c, 1, where, "has zone script %d, which life/ has not", o[i].field_24, 0);
        }
        if (o[i].track_mode == 3 && !in(c->has_track, o[i].track_number)) {
            say(c, 1, where, "walks track %d, which tracks/ has not", o[i].track_number, 0);
        }
        if (o[i].found_name >= 0 && !has_text(c, o[i].found_name)) {
            say(c, 1, where, "is named by text %d, which texts.txt has not", o[i].found_name, 0);
        }
        place(c, where, o[i].stage, o[i].room);
    }
}

/* ---- the scripts ------------------------------------------------------- */

/* The numbers after an instruction's name on a line (a bare number only:
 * an expression such as V3 stops the list). */
static int numbers(const char *p, int *out, int max)
{
    int n = 0;

    while (n < max) {
        char *end;
        long v;

        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '@' || *p == ';' || *p == '\0' || *p == '\n') {
            break;
        }
        v = strtol(p, &end, 10);
        if (end == p) {
            out[n++] = -32768;          /* not a number: not checked */
            while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n') {
                p++;
            }
            continue;
        }
        out[n++] = (int)v;
        p = end;
    }
    return n;
}

static void need(struct check *c, const char *where, const u8 *set, int n, const char *kind)
{
    char what[64];

    if (n == -32768 || n < 0) {
        return;
    }
    if (!in(set, n)) {
        snprintf(what, sizeof(what), "names %s %%d, which the project has not", kind);
        say(c, 1, where, what, n, 0);
    }
}

/* An animation a script plays on its own object, against the body of an
 * object that runs the script (objects.txt). */
static void anim_fits(struct check *c, const char *where, int script, int anim)
{
    int body = script >= 0 && script < MAX_N ? c->script_body[script] : -1;
    char what[120];

    if (anim < 0 || anim >= MAX_N || body < 0 || c->body_bones[body] <= 0 || c->anim_bones[anim] < 0
        || c->anim_bones[anim] == c->body_bones[body]) {
        return;
    }
    snprintf(what, sizeof(what), "plays animation %d, of %d bones, on body %d, of %d", anim,
             c->anim_bones[anim], body, c->body_bones[body]);
    say_text(c, 1, where, what);
}

static void script_refs(struct check *c, const char *text, int script)
{
    const char *p = text;
    int line = 1;

    while (p != NULL && *p != '\0') {
        char name[32], where[48];
        int v[16], n, k = 0, i, other = 0;

        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (p[0] == 'o' && isdigit((unsigned char)p[1])) {
            other = 1;          /* about another object, whose body is not known here */
            while (*p != '.' && *p != '\0' && *p != '\n') {
                p++;            /* oN. */
            }
            if (*p == '.') {
                p++;
            }
        }
        while ((isalnum((unsigned char)*p) || *p == '_') && k < 31) {
            name[k++] = *p++;
        }
        name[k] = '\0';
        n = numbers(p, v, 16);
        snprintf(where, sizeof(where), "life/%03d.life line %d", script, line);
        if (strncmp(name, "ANIM_", 5) == 0 && strcmp(name, "ANIM_SAMPLE") != 0
            && strcmp(name, "ANIM_RESET") != 0) {
            int count = strcmp(name, "ANIM_MOVE") == 0 ? 7 : 1;

            for (i = 0; i < count && i < n; i++) {
                need(c, where, c->has_anim, v[i], "animation");
                if (!other) {
                    anim_fits(c, where, script, v[i]);
                }
            }
        } else if (strcmp(name, "ANIM_SAMPLE") == 0 && n >= 2) {
            need(c, where, c->has_sound, v[0], "sound");
            need(c, where, c->has_anim, v[1], "animation");
        } else if ((strcmp(name, "SAMPLE") == 0 || strcmp(name, "REP_SAMPLE") == 0
                    || strcmp(name, "SAMPLE_THEN") == 0) && n >= 1) {
            need(c, where, c->has_sound, v[0], "sound");
        } else if (strcmp(name, "MUSIC") == 0 && n >= 1) {
            need(c, where, c->has_music, v[0], "music");
        } else if ((strcmp(name, "LIFE") == 0 || strcmp(name, "FOUND_LIFE") == 0) && n >= 1) {
            need(c, where, c->has_life, v[0], "script");
        } else if ((strcmp(name, "BODY") == 0 || strcmp(name, "FOUND_BODY") == 0) && n >= 1) {
            need(c, where, c->has_body, v[0], "body");
        } else if ((strcmp(name, "MESSAGE") == 0 || strcmp(name, "FOUND_NAME") == 0) && n >= 1
                   && v[0] >= 0 && !has_text(c, v[0])) {
            say(c, 1, where, "names text %d, which texts.txt has not", v[0], 0);
        } else if (strcmp(name, "MOVE") == 0 && n >= 2 && v[0] == 3) {
            need(c, where, c->has_track, v[1], "track");
        } else if (strcmp(name, "STAGE") == 0 && n >= 2) {
            place(c, where, v[0], v[1]);
        }
        p = strchr(p, '\n');
        p = p != NULL ? p + 1 : NULL;
        line++;
    }
}

static void scripts(struct check *c)
{
    char name[64], error[160], where[96];
    int i;

    for (i = 0; i < MAX_N; i++) {
        char *text;
        struct wbuf b;

        if (c->has_life[i]) {
            snprintf(name, sizeof(name), "life/%03d.life", i);
            text = read_text(c->dir, name);
            wb_init(&b);
            if (text == NULL) {
                say(c, 1, name, "does not read", 0, 0);
            } else if (!life_assemble(text, &b, error, sizeof(error))) {
                say(c, 1, name, "does not assemble:", 0, 0);
                c->report(1, name, error, c->user);    /* the reason, not counted again */
            } else {
                script_refs(c, text, i);
            }
            wb_free(&b);
            free(text);
        }
        if (c->has_track[i]) {
            snprintf(name, sizeof(name), "tracks/%03d.track", i);
            text = read_text(c->dir, name);
            wb_init(&b);
            if (text == NULL) {
                say(c, 1, name, "does not read", 0, 0);
            } else if (!track_assemble(text, &b, error, sizeof(error))) {
                say(c, 1, name, "does not assemble:", 0, 0);
                c->report(1, name, error, c->user);
            } else {
                /* a track's points: GOTO <room> ..., WARP <room> ... */
                const char *p = text;
                int line = 1;

                while (p != NULL && *p != '\0') {
                    int v[6];

                    while (*p == ' ' || *p == '\t') {
                        p++;
                    }
                    if ((strncmp(p, "GOTO", 4) == 0 || strncmp(p, "WARP", 4) == 0)
                        && numbers(p + (p[4] == '_' ? 6 : 4), v, 1) == 1 && v[0] < 0) {
                        snprintf(where, sizeof(where), "%s line %d", name, line);
                        say(c, 1, where, "goes to room %d", v[0], 0);
                    }
                    p = strchr(p, '\n');
                    p = p != NULL ? p + 1 : NULL;
                    line++;
                }
            }
            wb_free(&b);
            free(text);
        }
    }
}

int project_check(const char *dir, void (*report)(int error, const char *where, const char *what,
                                                  void *user),
                  void *user, int *warnings)
{
    static struct check c;
    char name[80];
    int start_floor = 0, start_room = 0;

    memset(&c, 0, sizeof(c));
    c.dir = dir;
    c.report = report;
    c.user = user;
    if (!project_settings_of(dir, name, sizeof(name), &start_floor, &start_room)) {
        say(&c, 1, "project.ini", "is missing", 0, 0);
    }
    inventory(&c);
    bones(&c);
    menu_texts(&c);
    floors(&c, start_floor, start_room);
    objects(&c);
    scripts(&c);
    if (warnings != NULL) {
        *warnings = c.warnings;
    }
    return c.errors;
}
