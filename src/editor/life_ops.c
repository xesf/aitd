/*
 * life_ops.c - the life script opcodes and variables of each title, by
 * name and operand shape, for the editor's listing and for the script
 * text (life_text.c).
 *
 * The operand shapes per title are the ones tools/life/lifecheck.py and
 * tgcheck.py confirm by parsing every script of each title to its exact
 * length (w a word, e an expression, j a jump, M a multi case, T a sample
 * table, L a counted expression list).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "life.h"
#include "editor/life_ops.h"

struct op_shape {
    const char *name;
    const char *shape;
};

/* Alone in the Dark 2 and 3, Jack in the Dark, and Time Gate below 102. */
static const struct op_shape s_ops[] = {
    { "DO_MOVE", "" }, { "ANIM_ONCE", "ww" }, { "ANIM_ALL_ONCE", "ww" }, { "BODY", "e" },
    { "IF_EQUAL", "eej" }, { "IF_DIFFERENT", "eej" }, { "IF_SUP_EQUAL", "eej" },
    { "IF_SUP", "eej" }, { "IF_INF_EQUAL", "eej" }, { "IF_INF", "eej" }, { "GOTO", "j" },
    { "RETURN", "" }, { "END", "" }, { "ANIM_REPEAT", "w" }, { "ANIM_MOVE", "wwwwwww" },
    { "MOVE", "ww" }, { "HIT", "wwwwew" }, { "MESSAGE", "w" }, { "VAR", "we" }, { "INC", "w" },
    { "DEC", "w" }, { "ADD", "we" }, { "SUB", "we" }, { "LIFE_MODE", "w" }, { "SWITCH", "e" },
    { "CASE", "wj" }, { "START_CHRONO", "" }, { "MULTI_CASE", "M" }, { "FOUND", "w" },
    { "LIFE", "w" }, { "DELETE", "e" }, { "TAKE", "w" }, { "IN_HAND", "e" }, { "READ", "ww" },
    { "ANIM_SAMPLE", "eww" }, { "SPECIAL", "w" }, { "DO_REAL_ZV", "" }, { "SAMPLE", "w" },
    { "TYPE", "w" }, { "GAME_OVER", "" }, { "MANUAL_ROT", "" }, { "RND_FREQ", "w" },
    { "MUSIC", "w" }, { "SET_BETA", "ww" }, { "DO_ROT_ZV", "" }, { "STAGE", "wwwww" },
    { "FOUND_NAME", "w" }, { "FOUND_FLAG", "w" }, { "FOUND_LIFE", "w" },
    { "CAMERA_TARGET", "w" }, { "DROP", "ew" }, { "FIRE", "ewwwwwe" }, { "TEST_COL", "w" },
    { "FOUND_BODY", "w" }, { "SET_ALPHA", "ww" }, { "DO_MAX_ZV", "" },
    { "PUT", "wwwwwwwww" }, { "DO_NORMAL_ZV", "" }, { "DO_CARRE_ZV", "" },
    { "SAMPLE_THEN", "ww" }, { "LIGHT", "w" }, { "SHAKING", "w" }, { "INVENTORY", "w" },
    { "FOUND_WEIGHT", "w" }, { "PUT_AT", "ww" }, { "DEF_ZV", "wwwwww" }, { "HIT_OBJECT", "ww" },
    { "ANGLE", "www" }, { "REP_SAMPLE", "ww" }, { "THROW", "wwwwwww" }, { "WATER", "w" },
    { "PICTURE", "www" }, { "STOP_SAMPLE", "" }, { "NEXT_MUSIC", "w" }, { "FADE_MUSIC", "w" },
    { "STOP_HIT_OBJECT", "" }, { "COPY_ANGLE", "w" }, { "SAMPLE_THEN_REPEAT", "ww" },
    { "WAIT_GAME_OVER", "" }, { "GET_MATRICE", "" }, { "STAGE_LIFE", "w" },
    { "CONTINUE_TRACK", "" }, { "ANIM_RESET", "ww" }, { "RESET_MOVE_MANUAL", "" },
    { "PLUIE", "w" }, { "ANIM_HYBRIDE_ONCE", "ww" }, { "ANIM_HYBRIDE_REPEAT", "ww" },
    { "MODIF_C_VAR", "we" }, { "CALL_INVENTORY", "" }, { "BODY_RESET", "ee" },
    { "DEL_INVENTORY", "" }, { "SET_INVENTORY", "w" }, { "PLAY_SEQUENCE", "www" },
    { "2D_ANIM_SAMPLE", "eww" }, { "SET_GROUND", "w" }, { "PROTECT", "" },
    { "DEF_ABS_ZV", "wwwwww" }, { "DEF_SEQUENCE_SAMPLE", "T" },
    { "READ_ON_PICTURE", "wwwwwwww" }, { "FIRE_UP_DOWN", "ewwwwwwe" },
    { "DO_ROT_CLUT", "www" }, { "STOP_CLUT", "" }
};

#define OP_COUNT ((int)(sizeof(s_ops) / sizeof(s_ops[0])))

/* Alone in the Dark 1's order, by name into s_ops or its own. */
static const char *const s_aitd1_names[] = {
    "DO_MOVE", "ANIM_ONCE", "ANIM_ALL_ONCE", "BODY", "IF_EQUAL", "IF_DIFFERENT",
    "IF_SUP_EQUAL", "IF_SUP", "IF_INF_EQUAL", "IF_INF", "GOTO", "RETURN", "END",
    "ANIM_REPEAT", "ANIM_MOVE", "MOVE", "HIT", "MESSAGE", "MESSAGE_VALUE", "VAR", "INC", "DEC",
    "ADD", "SUB", "LIFE_MODE", "SWITCH", "CASE", "CAMERA", "START_CHRONO", "MULTI_CASE",
    "FOUND", "LIFE", "DELETE", "TAKE", "IN_HAND", "READ", "ANIM_SAMPLE", "SPECIAL",
    "DO_REAL_ZV", "SAMPLE", "TYPE", "GAME_OVER", "MANUAL_ROT", "RND_FREQ", "MUSIC",
    "SET_BETA", "DO_ROT_ZV", "STAGE", "FOUND_NAME", "FOUND_FLAG", "FOUND_LIFE",
    "CAMERA_TARGET", "DROP", "FIRE", "TEST_COL", "FOUND_BODY", "SET_ALPHA", "STOP_BETA",
    "DO_MAX_ZV", "PUT", "C_VAR", "DO_NORMAL_ZV", "DO_CARRE_ZV", "SAMPLE_THEN", "LIGHT",
    "SHAKING", "INVENTORY", "FOUND_WEIGHT", "UP_COOR_Y", "SPEED", "PUT_AT", "DEF_ZV",
    "HIT_OBJECT", "GET_HARD_CLIP", "ANGLE", "REP_SAMPLE", "THROW", "WATER", "PICTURE",
    "STOP_SAMPLE", "NEXT_MUSIC", "FADE_MUSIC", "STOP_HIT_OBJECT", "COPY_ANGLE",
    "END_SEQUENCE", "SAMPLE_THEN_REPEAT", "WAIT_GAME_OVER"
};

/* Shapes that differ from s_ops, per title. */
static const struct op_shape s_aitd1_shapes[] = {
    { "MESSAGE_VALUE", "ww" }, { "CAMERA", "w" }, { "STOP_BETA", "" }, { "C_VAR", "we" },
    { "UP_COOR_Y", "" }, { "SPEED", "w" }, { "GET_HARD_CLIP", "" }, { "END_SEQUENCE", "" },
    { "FIRE", "wwwwww" }, { "SAMPLE", "e" }, { "REP_SAMPLE", "ew" }, { "SAMPLE_THEN", "ee" },
    { "SAMPLE_THEN_REPEAT", "ee" }, { "IN_HAND", "w" }, { "DELETE", "w" }, { "READ", "www" },
    { NULL, NULL }
};

static const struct op_shape s_jack_shapes[] = {
    { "PLAY_SEQUENCE", "w" }, { "SAMPLE", "e" }, { "SAMPLE_THEN", "ee" }, { "IN_HAND", "w" },
    { "DELETE", "w" }, { NULL, NULL }
};

/* Time Gate, read from TG320.EX_'s interpreter (tools/life/tgcheck.py). */
static const char *const s_tg_shapes[123] = {
    "", "ww", "ww", "e", "eej", "eej", "eej", "eej", "eej", "eej", "j", "", "", "w",
    "wwwwwww", "ww", "wwwwew", "w", "we", "w", "w", "we", "we", "w", "e", "wj", "", "M", "w",
    "w", "e", "w", "e", "ww", "ewww", "w", "", "ew", "w", "", "", "w", "ww", "ww", "",
    "wwwww", "w", "w", "w", "w", "ew", "ewwwwwe", "w", "w", "ww", "", "wwwwwwwww", "", "",
    "ewew", "w", "w", "w", "w", "we", "wwwwww", "ww", "www", "ew", "wwwwwww", "", "wwew",
    "w", "www", "www", "", "w", "ewew", "", "", "w", "", "ww", "", "", "ww", "ww", "we", "",
    "ee", "", "w", "www", "eww", "w", "", "wwwwww", "T", "wwwwwwww", "ewwwwwweww", "www",
    "", "eeej", "eeej", "", "ww", "", "", "www", "ww", "ww", "www", "www", "wwwww",
    "wwwwww", "wwwww", "ww", "ww", "", "", "", "L", ""
};

static const char *const s_tg_names[] = {      /* 102.. */
    "IF_IN", "IF_OUT", "OP104", "SET_VOLUME_SAMPLE", "OP106", "OP107", "FADE_IN_MUSIC",
    "SET_MUSIC_VOLUME", "MUSIC_AND_LOOP", "MUSIC_THEN", "MUSIC_THEN_LOOP",
    "START_FADE_IN_MUSIC", "START_FADE_IN_MUSIC_THEN", "START_FADE_IN_MUSIC_LOOP",
    "FADE_OUT_MUSIC_STOP", "MUSIC_ALTER_TEMPO", "REP_SAMPLE_N_TIME", "OP119", "OP120",
    "SAMPLE_LIST", "STOP_SAMPLE_LIST"
};

static const char *const s_var_names[] = {
    "VARS", "COL", "HARD_DEC", "HARD_COL", "HIT", "HIT_BY", "ANIM", "END_ANIM", "FRAME",
    "END_FRAME", "BODY", "MARK", "NUM_TRACK", "CHRONO", "ROOM_CHRONO", "DIST", "COL_BY",
    "IN_INVENTORY", "ACTION", "POSREL", "KEYBOARD_INPUT", "BUTTON", "COL_ANY", "ALPHA",
    "BETA", "GAMMA", "IN_HAND", "HIT_FORCE", "CAMERA", "RAND", "FALLING", "ROOM", "LIFE",
    "OBJECT_TAKEN", "MUSIC", "DEFINE", "STAGE", "THROW", "MATRIX", "MATERIAL",
    "TEST_PROTECT", "END_WAY", "DIV_BY_2"
};

/* Words after a variable, by its raw number: a count, or -1 for an
 * expression (lifecheck.py VAREXTRA, tgcheck.py TG_VARS). */
int life_var_extra(int raw)
{
    int aitd1 = game_current()->life_dialect == LIFE_DIALECT_AITD1;
    int tg = game_id() == GAME_TIMEGATE;

    switch (raw) {
    case 15: case 29: case 33: return 1;
    case 17: return -1;
    case 19: return tg ? -1 : 1;
    case 34: return tg ? 1 : 0;
    case 35: return aitd1 ? 2 : 1;
    case 37: return 1;
    case 38: return aitd1 ? 0 : 2;
    case 39: return aitd1 ? 1 : 0;
    case 42: return tg ? -1 : 0;
    default: return 0;
    }
}

const char *life_var_text(int raw)
{
    static char other[16];
    s16 v = life_var_map((s16)raw);

    if (v == LIFE_VAR_ROOM_Y) {
        return "ROOM_Y";
    }
    if (v == LIFE_VAR_TEST_ZV_END_ANIM) {
        return "TEST_ZV_END_ANIM";
    }
    if (v >= 0 && v < (s16)(sizeof(s_var_names) / sizeof(s_var_names[0]))) {
        return s_var_names[v];
    }
    snprintf(other, sizeof(other), "VAR%d", raw);
    return other;
}

static const char *find_shape(const struct op_shape *table, const char *name)
{
    int i;

    for (i = 0; table != NULL && table[i].name != NULL; i++) {
        if (strcmp(table[i].name, name) == 0) {
            return table[i].shape;
        }
    }
    return NULL;
}

/* The name and operand shape of a raw opcode; 0 when unknown. */
int life_op_lookup(int raw, const char **name, const char **shape)
{
    const struct op_shape *extra = NULL;
    const char *s;
    int i;

    if (game_current()->life_dialect == LIFE_DIALECT_AITD1) {
        if (raw < 0 || raw >= (int)(sizeof(s_aitd1_names) / sizeof(s_aitd1_names[0]))) {
            return 0;
        }
        *name = s_aitd1_names[raw];
        if ((s = find_shape(s_aitd1_shapes, *name)) != NULL) {
            *shape = s;
            return 1;
        }
        for (i = 0; i < OP_COUNT; i++) {
            if (strcmp(s_ops[i].name, *name) == 0) {
                *shape = s_ops[i].shape;
                return 1;
            }
        }
        return 0;
    }
    if (game_id() == GAME_TIMEGATE) {
        if (raw < 0 || raw >= 123) {
            return 0;
        }
        *name = raw < OP_COUNT ? s_ops[raw].name : s_tg_names[raw - OP_COUNT];
        *shape = s_tg_shapes[raw];
        return 1;
    }
    if (raw < 0 || raw >= OP_COUNT) {
        return 0;
    }
    if (game_id() == GAME_JACK) {
        extra = s_jack_shapes;
    }
    *name = s_ops[raw].name;
    *shape = (s = find_shape(extra, *name)) != NULL ? s : s_ops[raw].shape;
    return 1;
}

int life_op_find(const char *name)
{
    const char *n, *shape;
    int raw;

    for (raw = 0; raw < 256; raw++) {
        if (life_op_lookup(raw, &n, &shape) && strcmp(n, name) == 0) {
            return raw;
        }
    }
    return -1;
}

int life_var_find(const char *name)
{
    int raw;

    if (strncmp(name, "VAR", 3) == 0 && name[3] >= '0' && name[3] <= '9') {
        return atoi(name + 3);
    }
    for (raw = 0; raw < 128; raw++) {
        if (strcmp(life_var_text(raw), name) == 0) {
            return raw;
        }
    }
    return -1;
}
