/*
 * wr_text.c - the text tables: lines of @id:text in a text container's
 * entry (docs/formats.md, "Text and fonts"). The reader (text.c) skips
 * whatever is not a record; the model keeps it, so the table writes back
 * as it was read.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "editor/writer.h"

static char *copy(const u8 *from, size_t n)
{
    char *s = malloc(n + 1);

    if (s != NULL) {
        memcpy(s, from, n);
        s[n] = '\0';
    }
    return s;
}

/* A record starts at @, digits and a colon; returns the id, or -1. */
static int record_at(const u8 *p, const u8 *end, const u8 **text)
{
    int id = 0, digits = 0;

    if (p >= end || *p != '@') {
        return -1;
    }
    for (p++; p < end && *p >= '0' && *p <= '9' && digits < 6; p++, digits++) {
        id = id * 10 + (*p - '0');
    }
    if (digits == 0 || p >= end || *p != ':') {
        return -1;
    }
    *text = p + 1;
    return id;
}

int text_parse(const u8 *data, u32 size, struct wr_text_table *out)
{
    const u8 *end = data + size, *p = data, *text;
    int capacity = 0;

    memset(out, 0, sizeof(*out));
    while (p < end && record_at(p, end, &text) < 0) {
        p++;
    }
    out->before = copy(data, (size_t)(p - data));
    while (p < end) {
        struct wr_text_record *r;
        const u8 *line_end, *next;
        int id = record_at(p, end, &text);

        if (out->count == capacity) {
            struct wr_text_record *bigger;

            capacity = capacity == 0 ? 64 : capacity * 2;
            bigger = realloc(out->records, sizeof(*bigger) * (size_t)capacity);
            if (bigger == NULL) {
                text_table_release(out);
                return 0;
            }
            out->records = bigger;
        }
        for (line_end = text; line_end < end && *line_end != '\r' && *line_end != '\n';
             line_end++) {
        }
        /* the next record starts at an @ that opens a line */
        for (next = line_end; next < end; next++) {
            if ((next == data || next[-1] == '\n' || next[-1] == '\r')
                && record_at(next, end, &text) >= 0) {
                break;
            }
        }
        record_at(p, end, &text);
        r = &out->records[out->count++];
        r->id = id;
        r->text = copy(text, (size_t)(line_end - text));
        r->after = copy(line_end, (size_t)(next - line_end));
        p = next;
    }
    return 1;
}

void text_build(struct wbuf *out, const struct wr_text_table *table)
{
    char head[16];
    int i;

    if (table->before != NULL) {
        wb_bytes(out, table->before, strlen(table->before));
    }
    for (i = 0; i < table->count; i++) {
        const struct wr_text_record *r = &table->records[i];

        snprintf(head, sizeof(head), "@%d:", r->id);
        wb_bytes(out, head, strlen(head));
        wb_bytes(out, r->text, strlen(r->text));
        if (r->after != NULL) {
            wb_bytes(out, r->after, strlen(r->after));
        }
    }
}

void text_table_release(struct wr_text_table *table)
{
    int i;

    for (i = 0; i < table->count; i++) {
        free(table->records[i].text);
        free(table->records[i].after);
    }
    free(table->records);
    free(table->before);
    memset(table, 0, sizeof(*table));
}
