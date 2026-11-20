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

struct dis {
    const s16 *w;
    int len, pos, bad;
    struct wbuf *out;           /* NULL in the first pass */
    u8 *target;                 /* words that are jumped to */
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
        emitf(d, "V%d", word(d));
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
        d->target[target] = 1;
    }
    emitf(d, " @%d", target);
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

static void listing(struct dis *d, const u8 *script, u32 size)
{
    struct wbuf line;
    struct wbuf *out = d->out;
    int depth = 0, ends[64], nends = 0;

    d->pos = 0;
    while (d->pos < d->len) {
        int start = d->pos, k;

        while (nends > 0 && ends[nends - 1] <= start) {
            nends--;
            depth--;
        }
        if (out != NULL && d->target[start]) {
            emitf(d, "@%d:\n", start);
        }
        wb_init(&line);
        d->out = out != NULL ? &line : NULL;
        d->bad = 0;
        if (instruction(d)) {
            if (out != NULL) {
                for (k = 0; k < depth; k++) {
                    wb_bytes(out, "  ", 2);
                }
                wb_bytes(out, line.data, line.size);
                wb_bytes(out, "\n", 1);
            }
            /* an IF runs what lies up to its target */
            if ((d->w[start] & 0x7fff) >= 4 && (d->w[start] & 0x7fff) <= 9 && nends < 64) {
                int target = d->pos + d->w[d->pos - 1];

                if (target > d->pos) {
                    ends[nends++] = target;
                    depth++;
                }
            }
        } else {
            /* the rest as words */
            d->out = out;
            d->pos = start;
            if (out != NULL) {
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
    if ((size & 1) && out != NULL) {
        emitf(d, "BYTE %d\n", script[size - 1]);
    }
}

char *life_disassemble(const u8 *script, u32 size)
{
    struct dis d;
    struct wbuf out;
    s16 *words;
    int i;

    memset(&d, 0, sizeof(d));
    d.len = (int)(size / 2);
    words = malloc(sizeof(*words) * (size_t)(d.len > 0 ? d.len : 1));
    d.target = calloc((size_t)(d.len > 0 ? d.len : 1), 1);
    if (words == NULL || d.target == NULL) {
        free(words);
        free(d.target);
        return NULL;
    }
    for (i = 0; i < d.len; i++) {
        words[i] = (s16)(script[i * 2] | (script[i * 2 + 1] << 8));
    }
    d.w = words;
    listing(&d, script, size);      /* finds the labels */
    wb_init(&out);
    d.out = &out;
    listing(&d, script, size);
    wb_u8(&out, 0);
    free(words);
    free(d.target);
    if (out.failed) {
        wb_free(&out);
        return NULL;
    }
    return (char *)out.data;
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
            jump_in(a);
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
