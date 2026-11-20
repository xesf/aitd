/*
 * track_text.c - tracks (LISTTRAK.PAK) as text and back, as life_text.c
 * does for life scripts: the text holds every word, so assembling it
 * gives the same bytes.
 *
 * One command a line, its words after it (actor.c, actor_do_move):
 *
 *     GOTO <room> <x> <z>               walk to a point
 *     GOTO_Y <room> <x> <y> <z> <time>  walk there while climbing to y
 *     WARP <room> <x> <y> <z>           be there at once
 *     ROTATE <beta>   ANGLES <alpha> <beta> <gamma>
 *     MARK <n>        SKIP <word>
 *     STAIRS_X <x> <y> <z>   STAIRS_Z <x> <y> <z>
 *     END  REWIND  STOP  COL_OFF  COL_ON  FALL_OFF  FALL_ON  STORE_POS
 *     WALK  RUN  STAND  BACK            (Alone in the Dark 1)
 *     WORDS <w> ...   BYTE <b>          as they are
 *
 * Alone in the Dark 1 numbers the commands its own way (track_op_map in
 * actor.c); the names are the same.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "actor.h"
#include "game.h"
#include "editor/writer.h"

struct track_cmd {
    int op;                     /* enum track_op */
    const char *name;
    int words;                  /* after the command */
};

static const struct track_cmd s_cmds[] = {
    { TRACK_OP_WARP, "WARP", 4 }, { TRACK_OP_GOTO_POS, "GOTO", 3 }, { TRACK_OP_END, "END", 0 },
    { TRACK_OP_REWIND, "REWIND", 0 }, { TRACK_OP_MARK, "MARK", 1 }, { TRACK_OP_STOP, "STOP", 0 },
    { TRACK_OP_ROTATE, "ROTATE", 1 }, { TRACK_OP_COL_OFF, "COL_OFF", 0 },
    { TRACK_OP_COL_ON, "COL_ON", 0 }, { TRACK_OP_SKIP_WORD, "SKIP", 1 },
    { TRACK_OP_FALL_OFF, "FALL_OFF", 0 }, { TRACK_OP_FALL_ON, "FALL_ON", 0 },
    { TRACK_OP_GOTO_POS_Y, "GOTO_Y", 5 }, { TRACK_OP_STORE_POS, "STORE_POS", 0 },
    { TRACK_OP_STAIRS_X, "STAIRS_X", 3 }, { TRACK_OP_STAIRS_Z, "STAIRS_Z", 3 },
    { TRACK_OP_ANGLES, "ANGLES", 3 }, { TRACK_OP_WALK, "WALK", 0 }, { TRACK_OP_RUN, "RUN", 0 },
    { TRACK_OP_STAND, "STAND", 0 }, { TRACK_OP_BACK, "BACK", 0 }
};

#define CMD_COUNT ((int)(sizeof(s_cmds) / sizeof(s_cmds[0])))

/* Alone in the Dark 1's numbers, by raw number (actor.c track_op_map). */
static const int s_aitd1[] = {
    TRACK_OP_WARP, TRACK_OP_GOTO_POS, TRACK_OP_END, TRACK_OP_REWIND, TRACK_OP_MARK,
    TRACK_OP_WALK, TRACK_OP_RUN, TRACK_OP_STAND, TRACK_OP_BACK, TRACK_OP_ROTATE,
    TRACK_OP_COL_OFF, TRACK_OP_COL_ON, TRACK_OP_SKIP_WORD, TRACK_OP_FALL_OFF, TRACK_OP_FALL_ON,
    TRACK_OP_GOTO_POS_Y, TRACK_OP_STORE_POS, TRACK_OP_STAIRS_X, TRACK_OP_STAIRS_Z, TRACK_OP_ANGLES
};

static int aitd1(void)
{
    return game_current()->life_dialect == LIFE_DIALECT_AITD1;
}

/* The command of a raw number, or NULL. */
static const struct track_cmd *cmd_of_raw(int raw)
{
    int op = raw, i;

    if (aitd1()) {
        if (raw < 0 || raw >= (int)(sizeof(s_aitd1) / sizeof(s_aitd1[0]))) {
            return NULL;
        }
        op = s_aitd1[raw];
    } else if (op >= TRACK_OP_WALK) {
        return NULL;            /* AITD1's own */
    }
    for (i = 0; i < CMD_COUNT; i++) {
        if (s_cmds[i].op == op) {
            return &s_cmds[i];
        }
    }
    return NULL;
}

static int raw_of(const struct track_cmd *c)
{
    int i;

    if (!aitd1()) {
        return c->op < TRACK_OP_WALK ? c->op : -1;
    }
    for (i = 0; i < (int)(sizeof(s_aitd1) / sizeof(s_aitd1[0])); i++) {
        if (s_aitd1[i] == c->op) {
            return i;
        }
    }
    return -1;
}

char *track_disassemble(const u8 *track, u32 size)
{
    struct wbuf out;
    int len = (int)(size / 2), pos = 0, k;
    char line[64];

    wb_init(&out);
    while (pos < len) {
        int raw = (s16)(track[pos * 2] | (track[pos * 2 + 1] << 8));
        const struct track_cmd *c = cmd_of_raw(raw);

        if (c == NULL || pos + 1 + c->words > len) {
            wb_bytes(&out, "WORDS", 5);     /* the rest as it is */
            for (; pos < len; pos++) {
                snprintf(line, sizeof(line), " %d", (s16)(track[pos * 2] | (track[pos * 2 + 1] << 8)));
                wb_bytes(&out, line, strlen(line));
            }
            wb_bytes(&out, "\n", 1);
            break;
        }
        wb_bytes(&out, c->name, strlen(c->name));
        for (k = 1; k <= c->words; k++) {
            snprintf(line, sizeof(line), " %d",
                     (s16)(track[(pos + k) * 2] | (track[(pos + k) * 2 + 1] << 8)));
            wb_bytes(&out, line, strlen(line));
        }
        wb_bytes(&out, "\n", 1);
        pos += 1 + c->words;
    }
    if (size & 1) {
        snprintf(line, sizeof(line), "BYTE %d\n", track[size - 1]);
        wb_bytes(&out, line, strlen(line));
    }
    wb_u8(&out, 0);
    if (out.failed) {
        wb_free(&out);
        return NULL;
    }
    return (char *)out.data;
}

int track_assemble(const char *text, struct wbuf *out, char *error, size_t error_size)
{
    const char *p = text;
    int line = 1;

    if (error_size > 0) {
        error[0] = '\0';
    }
    while (*p != '\0') {
        char name[32];
        size_t n = 0;
        const struct track_cmd *c = NULL;
        int i, words = 0, raw = -1;

        while (*p == ' ' || *p == '\t') {
            p++;
        }
        while ((isalnum((unsigned char)*p) || *p == '_') && n + 1 < sizeof(name)) {
            name[n++] = *p++;
        }
        name[n] = '\0';
        if (n > 0) {
            if (strcmp(name, "WORDS") == 0 || strcmp(name, "BYTE") == 0) {
                words = -1;
            } else {
                for (i = 0; i < CMD_COUNT && strcmp(s_cmds[i].name, name) != 0; i++) {
                }
                if (i == CMD_COUNT || (raw = raw_of(&s_cmds[i])) < 0) {
                    snprintf(error, error_size, "line %d: no command %s here", line, name);
                    return 0;
                }
                c = &s_cmds[i];
                wb_u16(out, (u16)raw);
            }
            for (;;) {
                char *end;
                long v;

                while (*p == ' ' || *p == '\t') {
                    p++;
                }
                if (*p == '\0' || *p == '\n' || *p == '\r' || *p == ';') {
                    break;
                }
                v = strtol(p, &end, 10);
                if (end == p) {
                    snprintf(error, error_size, "line %d: a number is missing", line);
                    return 0;
                }
                p = end;
                if (strcmp(name, "BYTE") == 0) {
                    wb_u8(out, (u8)v);
                } else {
                    wb_u16(out, (u16)v);
                }
                words++;
            }
            if (c != NULL && words != c->words) {
                snprintf(error, error_size, "line %d: %s takes %d number%s", line, name, c->words,
                         c->words == 1 ? "" : "s");
                return 0;
            }
        }
        while (*p != '\0' && *p != '\n') {
            p++;
        }
        if (*p == '\n') {
            p++;
            line++;
        }
    }
    return !out->failed;
}
