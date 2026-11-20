/*
 * life_text.c - life scripts as text and back.
 *
 * The text holds every word of the script, so that assembling it gives
 * the same bytes. One instruction a line:
 *
 *     @20:                         a label: word 20, a jump's target
 *     IF_EQUAL o2.HARD_DEC 1 @20   operands in the opcode's shape
 *     o5.ANIM_ONCE 3 -1            oN. runs it on object N
 *     MULTI_CASE 3 1 2 3 @40       M: a count, the values, a jump
 *     DEF_SEQUENCE_SAMPLE 1 7 9    T: a count, then two words each
 *     SAMPLE_LIST 2 V3 ROOM        L: a count, then the expressions
 *     WORDS 12 -1                  words as they are
 *     BYTE 0                       a script's odd last byte
 *
 * An IF_ without a label opens a block that ENDIF closes: its jump goes
 * to the word after the block. ELSE in a block is a GOTO past the rest of
 * the block, and the IF's jump goes to the word after that GOTO. The
 * listing shows an IF that way when its jump lands on an instruction
 * inside what holds it, and a GOTO forward that ends what it runs as its
 * ELSE, so the words come back the same.
 *
 * Operand shapes (life_ops.c): w a word, e an expression, j a jump to a
 * label. An expression is one token: a number is a constant, Vn variable
 * n of VARS.ITD, and a name is one of the game's variables, with oN. in
 * front for another object's, and its words in brackets after it: DIST(4)
 * for a word, POSREL(ANIM) for an expression. OPn and VARn name an opcode
 * or a variable by number. A semicolon starts a comment. Leading spaces
 * (the listing indents what an IF runs) do not count.
 *
 * A jump names a label; a label that the text does not define is the word
 * of that number, so a jump into the middle of an instruction still
 * assembles to what it was. An opcode the title does not have stops the
 * listing, and the rest of the script is listed as WORDS.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "editor/life_ops.h"
#include "editor/writer.h"

/* ---- to text ----------------------------------------------------------- */

static s16 (*s_values)(int var);     /* the viewer's: V3=5 */

/* Per word of the script, from the first pass: where each instruction
 * starts and what it is, for the IF ... ELSE ... ENDIF blocks. */
enum { KIND_NONE, KIND_IF, KIND_GOTO, KIND_OTHER };

struct dis {
    const s16 *w;
    int len, pos, bad;
    struct wbuf *out;           /* NULL in the first pass */
    int *target;                /* jumps to each word, the blocks' own left out */
    u8 *kind;                   /* KIND_* at an instruction's first word */
    int *next;                  /* the word after that instruction */
    int *jump_to;               /* an IF's or a GOTO's target */
    int *block_end;             /* at an IF that opens a block: its ENDIF's word */
    int *else_at;               /* and its ELSE's (the GOTO's) word, or -1 */
    int stop;                   /* where the instructions stop (WORDS after) */
    int no_jump;                /* the instruction's jump is the block's */
    int want_lines;
    int *line_at;               /* the second pass: each line's word, or -1 */
    int lines, line_capacity;
};

static int word(struct dis *d)
{
    if (d->pos >= d->len) {
        d->bad = 1;
        return 0;
    }
    return d->w[d->pos++];
}

static void emit(struct dis *d, const char *text)
{
    if (d->out != NULL) {
        wb_bytes(d->out, text, strlen(text));
    }
}

static void emitf(struct dis *d, const char *fmt, int v)
{
    char text[32];

    snprintf(text, sizeof(text), fmt, v);
    emit(d, text);
}

/* The name that assembles back to this raw number. */
static void op_name(struct dis *d, int raw)
{
    const char *name, *shape;

    if (life_op_lookup(raw, &name, &shape) && life_op_find(name) == raw) {
        emit(d, name);
    } else {
        emitf(d, "OP%d", raw);
    }
}

static void var_name(struct dis *d, int raw)
{
    const char *name = life_var_text(raw);

    if (life_var_find(name) == raw) {
        emit(d, name);
    } else {
        emitf(d, "VAR%d", raw);
    }
}

static void expression(struct dis *d)
{
    int op = word(d), extra;

    if (d->bad) {
        return;
    }
    if (op == -1) {
        emitf(d, "%d", word(d));
        return;
    }
    if (op == 0) {
        int v = word(d);

        emitf(d, "V%d", v);
        if (s_values != NULL) {
            emitf(d, "=%d", s_values(v));
        }
        return;
    }
    if (op & 0x8000) {
        emitf(d, "o%d.", word(d));
    }
    var_name(d, op & 0x7fff);
    extra = life_var_extra(op & 0x7fff);
    if (extra < 0) {
        emit(d, "(");
        expression(d);
        emit(d, ")");
    }
    while (extra-- > 0) {
        emitf(d, "(%d)", word(d));
    }
}

static void jump(struct dis *d)
{
    int off = word(d), target = d->pos + off;

    if (d->out == NULL && target >= 0 && target < d->len) {
        d->target[target]++;
    }
    if (d->out == NULL) {
        d->jump_to[d->pos - 1] = target;        /* noted at the jump word */
    }
    if (!d->no_jump) {
        emitf(d, " @%d", target);
    }
}

/* One instruction; 0 when its opcode is unknown or it runs past the end. */
static int instruction(struct dis *d)
{
    const char *name, *shape, *c;
    int raw = word(d), i, n;

    if (!life_op_lookup(raw & 0x7fff, &name, &shape)) {
        return 0;
    }
    if (raw & 0x8000) {
        emitf(d, "o%d.", word(d));
    }
    op_name(d, raw & 0x7fff);
    for (c = shape; *c != '\0' && !d->bad; c++) {
        switch (*c) {
        case 'w':
            emitf(d, " %d", word(d));
            break;
        case 'e':
            emit(d, " ");
            expression(d);
            break;
        case 'j':
            jump(d);
            break;
        case 'M':
            n = word(d);
            emitf(d, " %d", n);
            for (i = 0; i < n && !d->bad; i++) {
                emitf(d, " %d", word(d));
            }
            jump(d);
            break;
        case 'T':
            n = word(d);
            emitf(d, " %d", n);
            for (i = 0; i < n * 2 && !d->bad; i++) {
                emitf(d, " %d", word(d));
            }
            break;
        case 'L':
            n = word(d);
            emitf(d, " %d", n);
            for (i = 0; i < n && !d->bad; i++) {
                emit(d, " ");
                expression(d);
            }
            break;
        default:
            break;
        }
    }
    return !d->bad;
}

/* The jump word's target, as the first pass noted it. */
static int target_of(struct dis *d, int start)
{
    return d->jump_to[d->next[start] - 1];
}

/* Which IFs open a block the text can show as IF ... ELSE ... ENDIF with
 * the same words: the IF's target is an instruction inside what holds it,
 * and when the instruction before that target is a GOTO forward, inside
 * it too, that GOTO is the ELSE. Their jumps then need no label. */
static void blocks(struct dis *d)
{
    int limits[64], depth = 0, at;
    int ends[64];

    for (at = 0; at < d->stop; at = d->next[at]) {
        int limit, t, g, e;

        while (depth > 0 && ends[depth - 1] <= at) {
            depth--;
        }
        if (d->kind[at] != KIND_IF || depth == 64) {
            continue;
        }
        limit = depth > 0 ? limits[depth - 1] : d->stop;
        t = target_of(d, at);
        if (t <= d->next[at] - 1 || t > limit || (t < d->stop && d->kind[t] == KIND_NONE)) {
            continue;
        }
        /* the instruction that ends at t */
        for (g = d->next[at]; g < t && d->next[g] != t; g = d->next[g]) {
        }
        d->block_end[at] = t;
        d->else_at[at] = -1;
        if (g < t && d->kind[g] == KIND_GOTO) {
            e = target_of(d, g);
            if (e > t && e <= limit && (e == d->stop || d->kind[e] != KIND_NONE)) {
                d->block_end[at] = e;
                d->else_at[at] = g;
                d->target[e]--;
            }
        }
        d->target[t]--;
        ends[depth] = d->block_end[at];
        /* what the IF runs ends at its ELSE */
        limits[depth] = d->else_at[at] >= 0 ? d->else_at[at] : t;
        depth++;
        /* an ELSE part's blocks end by the ENDIF: a second entry */
        if (d->else_at[at] >= 0 && depth < 64) {
            ends[depth - 1] = d->else_at[at];
            ends[depth] = d->block_end[at];
            limits[depth] = d->block_end[at];
            depth++;
        }
    }
}

static void note_line(struct dis *d, int at)
{
    if (d->out == NULL || !d->want_lines) {
        return;
    }
    if (d->lines == d->line_capacity) {
        int *bigger;

        d->line_capacity = d->line_capacity == 0 ? 256 : d->line_capacity * 2;
        bigger = realloc(d->line_at, sizeof(*bigger) * (size_t)d->line_capacity);
        if (bigger == NULL) {
            return;
        }
        d->line_at = bigger;
    }
    d->line_at[d->lines++] = at;
}

static void indent(struct wbuf *out, int depth)
{
    int k;

    for (k = 0; k < depth; k++) {
        wb_bytes(out, "  ", 2);
    }
}

static void listing(struct dis *d, const u8 *script, u32 size)
{
    struct wbuf line;
    struct wbuf *out = d->out;
    int depth = 0, ends[64], elses[64], nends = 0;

    d->pos = 0;
    while (d->pos < d->len) {
        int start = d->pos;

        if (out != NULL) {
            /* the blocks that end here */
            while (nends > 0 && ends[nends - 1] <= start) {
                nends--;
                depth--;
                if (elses[nends] != -2) {
                    indent(out, depth);
                    note_line(d, -1);
                    wb_bytes(out, "ENDIF\n", 6);
                }
            }
            if (d->target[start] > 0) {
                note_line(d, -1);
                emitf(d, "@%d:\n", start);
            }
            if (nends > 0 && elses[nends - 1] == start) {
                indent(out, depth - 1);
                note_line(d, start);
                wb_bytes(out, "ELSE\n", 5);
                elses[nends - 1] = -1;
                d->pos = d->next[start];
                continue;
            }
        }
        wb_init(&line);
        d->out = out != NULL ? &line : NULL;
        d->bad = 0;
        d->no_jump = out != NULL && d->block_end[start] >= 0;
        if (instruction(d)) {
            int raw = d->w[start];

            if (out == NULL) {
                const char *name, *shape;

                d->next[start] = d->pos;
                d->kind[start] = KIND_OTHER;
                if (!(raw & 0x8000) && life_op_lookup(raw, &name, &shape)) {
                    size_t k = strlen(shape);

                    if (strncmp(name, "IF_", 3) == 0 && k > 0 && shape[k - 1] == 'j') {
                        d->kind[start] = KIND_IF;
                    } else if (strcmp(name, "GOTO") == 0) {
                        d->kind[start] = KIND_GOTO;
                    }
                }
            } else {
                indent(out, depth);
                note_line(d, start);
                wb_bytes(out, line.data, line.size);
                wb_bytes(out, "\n", 1);
                if (d->block_end[start] >= 0 && nends < 64) {
                    ends[nends] = d->block_end[start];
                    elses[nends] = d->else_at[start];
                    nends++;
                    depth++;
                } else if ((raw & 0x7fff) >= 4 && (raw & 0x7fff) <= 9 && nends < 64) {
                    /* an IF with a label: indented up to its target */
                    int target = d->pos + d->w[d->pos - 1];

                    /* only inside what holds it, so the blocks' ENDIFs stay put */
                    if (target > d->pos && (nends == 0 || target <= ends[nends - 1])) {
                        ends[nends] = target;
                        elses[nends] = -2;      /* no ENDIF */
                        nends++;
                        depth++;
                    }
                }
            }
        } else {
            /* the rest as words */
            d->out = out;
            d->pos = start;
            if (out == NULL) {
                d->stop = start;
            } else {
                note_line(d, start);
                wb_bytes(out, "WORDS", 5);
                while (d->pos < d->len) {
                    emitf(d, " %d", d->w[d->pos++]);
                }
                wb_bytes(out, "\n", 1);
            }
            d->pos = d->len;
        }
        wb_free(&line);
        d->out = out;
    }
    while (out != NULL && nends > 0) {
        nends--;
        depth--;
        if (elses[nends] != -2) {
            indent(out, depth);
            note_line(d, -1);
            wb_bytes(out, "ENDIF\n", 6);
        }
    }
    if ((size & 1) && out != NULL) {
        note_line(d, -1);
        emitf(d, "BYTE %d\n", script[size - 1]);
    }
}

void life_text_values(s16 (*value)(int var))
{
    s_values = value;
}

char *life_disassemble_lines(const u8 *script, u32 size, int **line_at, int *lines)
{
    struct dis d;
    struct wbuf out;
    s16 *words;
    int i, n;

    memset(&d, 0, sizeof(d));
    d.len = (int)(size / 2);
    n = d.len + 1;
    words = malloc(sizeof(*words) * (size_t)n);
    d.target = calloc((size_t)n, sizeof(int));
    d.kind = calloc((size_t)n, 1);
    d.next = calloc((size_t)n, sizeof(int));
    d.jump_to = calloc((size_t)n, sizeof(int));
    d.block_end = malloc(sizeof(int) * (size_t)n);
    d.else_at = malloc(sizeof(int) * (size_t)n);
    if (words == NULL || d.target == NULL || d.kind == NULL || d.next == NULL || d.jump_to == NULL
        || d.block_end == NULL || d.else_at == NULL) {
        out.data = NULL;
        goto done;
    }
    for (i = 0; i < d.len; i++) {
        words[i] = (s16)(script[i * 2] | (script[i * 2 + 1] << 8));
    }
    for (i = 0; i < n; i++) {
        d.block_end[i] = d.else_at[i] = -1;
    }
    d.w = words;
    d.stop = d.len;
    listing(&d, script, size);      /* finds the instructions and the labels */
    blocks(&d);
    wb_init(&out);
    d.out = &out;
    d.want_lines = line_at != NULL;
    listing(&d, script, size);
    wb_u8(&out, 0);
    if (out.failed) {
        wb_free(&out);
        out.data = NULL;
    }
done:
    free(words);
    free(d.target);
    free(d.kind);
    free(d.next);
    free(d.jump_to);
    free(d.block_end);
    free(d.else_at);
    if (line_at != NULL && out.data != NULL) {
        *line_at = d.line_at;
        *lines = d.lines;
    } else {
        free(d.line_at);
    }
    return (char *)out.data;
}

char *life_disassemble(const u8 *script, u32 size)
{
    return life_disassemble_lines(script, size, NULL, NULL);
}

/* ---- from text --------------------------------------------------------- */

struct label {
    int name, at;
};

struct as {
    struct wbuf *out;
    const char *p;              /* in the current line */
    int line;
    char *error;
    size_t error_size;
    int failed;
    struct label *labels;
    int label_count, label_capacity;
    struct fix {
        size_t at;              /* byte offset of the jump word */
        int label, line;
    } *fixes;
    int fix_count, fix_capacity;
    struct block {
        size_t jump;            /* the IF's jump word, then the ELSE's GOTO's */
        int line, has_else;
    } blocks[64];
    int block_count;
};

static void fail(struct as *a, const char *what)
{
    if (!a->failed) {
        snprintf(a->error, a->error_size, "line %d: %s", a->line, what);
        a->failed = 1;
    }
}

static void skip_spaces(struct as *a)
{
    while (*a->p == ' ' || *a->p == '\t') {
        a->p++;
    }
}

static int at_end(struct as *a)
{
    skip_spaces(a);
    return *a->p == '\0' || *a->p == '\n' || *a->p == '\r' || *a->p == ';';
}

static int number(struct as *a, int *v)
{
    char *end;
    long n;

    skip_spaces(a);
    n = strtol(a->p, &end, 10);
    if (end == a->p) {
        fail(a, "a number is missing");
        return 0;
    }
    a->p = end;
    *v = (int)n;
    return 1;
}

static void put_word(struct as *a, int v)
{
    wb_u16(a->out, (u16)v);
}

/* A name: letters, digits, _ */
static int name(struct as *a, char *out, size_t size)
{
    size_t n = 0;

    while ((isalnum((unsigned char)*a->p) || *a->p == '_') && n + 1 < size) {
        out[n++] = *a->p++;
    }
    out[n] = '\0';
    return n > 0;
}

/* oN. in front: the object. */
static int object_prefix(struct as *a, int *object)
{
    const char *p = a->p;
    char *end;
    long n;

    if (*p != 'o' || !(isdigit((unsigned char)p[1]) || p[1] == '-')) {
        return 0;
    }
    n = strtol(p + 1, &end, 10);
    if (*end != '.') {
        return 0;
    }
    a->p = end + 1;
    *object = (int)n;
    return 1;
}

static void expression_in(struct as *a)
{
    char id[48];
    int v, object, raw, extra, has_object;

    skip_spaces(a);
    if (*a->p == '-' || isdigit((unsigned char)*a->p)) {
        number(a, &v);
        put_word(a, -1);
        put_word(a, v);
        return;
    }
    if (*a->p == 'V' && isdigit((unsigned char)a->p[1])) {
        a->p++;
        number(a, &v);
        put_word(a, 0);
        put_word(a, v);
        return;
    }
    has_object = object_prefix(a, &object);
    if (!name(a, id, sizeof(id)) || (raw = life_var_find(id)) < 0) {
        fail(a, "an unknown variable");
        return;
    }
    put_word(a, has_object ? (raw | 0x8000) : raw);
    if (has_object) {
        put_word(a, object);
    }
    extra = life_var_extra(raw);
    if (extra < 0) {
        if (*a->p++ != '(') {
            fail(a, "( is missing after the variable");
            return;
        }
        expression_in(a);
        if (*a->p++ != ')') {
            fail(a, ") is missing");
        }
        return;
    }
    while (extra-- > 0 && !a->failed) {
        if (*a->p++ != '(' || !number(a, &v) || *a->p++ != ')') {
            fail(a, "the variable's (n) is missing");
            return;
        }
        put_word(a, v);
    }
}

static void jump_in(struct as *a)
{
    int label;

    skip_spaces(a);
    if (*a->p++ != '@' || !number(a, &label)) {
        fail(a, "a jump needs @label");
        return;
    }
    if (a->fix_count == a->fix_capacity) {
        struct fix *bigger;

        a->fix_capacity = a->fix_capacity == 0 ? 64 : a->fix_capacity * 2;
        bigger = realloc(a->fixes, sizeof(*bigger) * (size_t)a->fix_capacity);
        if (bigger == NULL) {
            fail(a, "out of memory");
            return;
        }
        a->fixes = bigger;
    }
    a->fixes[a->fix_count].at = a->out->size;
    a->fixes[a->fix_count].label = label;
    a->fixes[a->fix_count].line = a->line;
    a->fix_count++;
    put_word(a, 0);
}

static void define_label(struct as *a, int label)
{
    if (a->label_count == a->label_capacity) {
        struct label *bigger;

        a->label_capacity = a->label_capacity == 0 ? 64 : a->label_capacity * 2;
        bigger = realloc(a->labels, sizeof(*bigger) * (size_t)a->label_capacity);
        if (bigger == NULL) {
            fail(a, "out of memory");
            return;
        }
        a->labels = bigger;
    }
    a->labels[a->label_count].name = label;
    a->labels[a->label_count].at = (int)(a->out->size / 2);
    a->label_count++;
}

/* A block's jump word to the word the text has reached. */
static void land(struct as *a, size_t jump)
{
    wb_set_u16(a->out, jump, (u16)((int)(a->out->size / 2) - (int)(jump / 2 + 1)));
}

/* ELSE and ENDIF; 1 when the line was one. */
static int block_in(struct as *a, const char *id)
{
    struct block *b = a->block_count > 0 ? &a->blocks[a->block_count - 1] : NULL;

    if (strcmp(id, "ELSE") == 0) {
        size_t jump;

        if (b == NULL || b->has_else) {
            fail(a, b == NULL ? "ELSE without IF" : "a second ELSE");
            return 1;
        }
        /* a GOTO past the ELSE part ends what the IF runs */
        put_word(a, life_op_find("GOTO"));
        jump = a->out->size;
        put_word(a, 0);
        land(a, b->jump);
        b->jump = jump;
        b->has_else = 1;
        return 1;
    }
    if (strcmp(id, "ENDIF") == 0) {
        if (b == NULL) {
            fail(a, "ENDIF without IF");
            return 1;
        }
        land(a, b->jump);
        a->block_count--;
        return 1;
    }
    return 0;
}

static void line_in(struct as *a)
{
    char id[48];
    const char *name_s, *shape, *c;
    int object, has_object, raw, n, i, v;

    if (at_end(a)) {
        return;
    }
    if (*a->p == '@') {
        a->p++;
        if (number(a, &v) && *a->p++ == ':') {
            define_label(a, v);
        } else {
            fail(a, "a label is @n:");
        }
        return;
    }
    has_object = object_prefix(a, &object);
    if (!name(a, id, sizeof(id))) {
        fail(a, "an instruction is missing");
        return;
    }
    if (!has_object && block_in(a, id)) {
        if (!a->failed && !at_end(a)) {
            fail(a, "nothing goes after ELSE or ENDIF");
        }
        return;
    }
    if (strcmp(id, "WORDS") == 0) {
        while (!at_end(a) && number(a, &v)) {
            put_word(a, v);
        }
        return;
    }
    if (strcmp(id, "BYTE") == 0) {
        if (number(a, &v)) {
            wb_u8(a->out, (u8)v);
        }
        return;
    }
    raw = strncmp(id, "OP", 2) == 0 && isdigit((unsigned char)id[2]) ? atoi(id + 2)
                                                                     : life_op_find(id);
    if (raw < 0 || !life_op_lookup(raw, &name_s, &shape)) {
        fail(a, "an unknown instruction");
        return;
    }
    put_word(a, has_object ? (raw | 0x8000) : raw);
    if (has_object) {
        put_word(a, object);
    }
    for (c = shape; *c != '\0' && !a->failed; c++) {
        switch (*c) {
        case 'w':
            if (number(a, &v)) {
                put_word(a, v);
            }
            break;
        case 'e':
            expression_in(a);
            break;
        case 'j':
            if (c[1] == '\0' && strncmp(id, "IF_", 3) == 0 && !has_object && at_end(a)) {
                /* no label: the block up to its ENDIF */
                if (a->block_count == 64) {
                    fail(a, "IFs inside 64 others");
                    break;
                }
                a->blocks[a->block_count].jump = a->out->size;
                a->blocks[a->block_count].line = a->line;
                a->blocks[a->block_count].has_else = 0;
                a->block_count++;
                put_word(a, 0);
            } else {
                jump_in(a);
            }
            break;
        case 'M':
            if (number(a, &n)) {
                put_word(a, n);
                for (i = 0; i < n && number(a, &v); i++) {
                    put_word(a, v);
                }
                jump_in(a);
            }
            break;
        case 'T':
            if (number(a, &n)) {
                put_word(a, n);
                for (i = 0; i < n * 2 && number(a, &v); i++) {
                    put_word(a, v);
                }
            }
            break;
        case 'L':
            if (number(a, &n)) {
                put_word(a, n);
                for (i = 0; i < n && !a->failed; i++) {
                    expression_in(a);
                }
            }
            break;
        default:
            break;
        }
    }
    if (!a->failed && !at_end(a)) {
        fail(a, "more operands than the instruction takes");
    }
}

int life_assemble(const char *text, struct wbuf *out, char *error, size_t error_size)
{
    struct as a;
    int i, k;

    memset(&a, 0, sizeof(a));
    a.out = out;
    a.error = error;
    a.error_size = error_size;
    if (error_size > 0) {
        error[0] = '\0';
    }
    a.p = text;
    for (a.line = 1; *a.p != '\0' && !a.failed; a.line++) {
        line_in(&a);
        while (*a.p != '\0' && *a.p != '\n') {
            a.p++;
        }
        if (*a.p == '\n') {
            a.p++;
        }
    }
    if (!a.failed && a.block_count > 0) {
        a.line = a.blocks[a.block_count - 1].line;
        fail(&a, "this IF has no ENDIF");
    }
    /* jumps: a defined label's new place, else the word of that number */
    for (i = 0; i < a.fix_count && !a.failed; i++) {
        int target = a.fixes[i].label;
        int after = (int)(a.fixes[i].at / 2) + 1;

        for (k = 0; k < a.label_count; k++) {
            if (a.labels[k].name == a.fixes[i].label) {
                target = a.labels[k].at;
                break;
            }
        }
        wb_set_u16(out, a.fixes[i].at, (u16)(target - after));
    }
    free(a.labels);
    free(a.fixes);
    if (out->failed) {
        fail(&a, "out of memory");
    }
    return !a.failed;
}
