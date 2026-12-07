/*
 * ed_life.c - the life script viewer: every script of LISTLIFE.PAK as
 * text (life_text.c: IF ... ELSE ... ENDIF blocks, coloured), with the
 * game's variables shown at their current values, and beside it the
 * tracks it goes with (ed_linked.c). A bar marks the lines the script ran
 * the last time it ran (life.c keeps them). Under the listing are the
 * scripts and the objects that run the selected one: click either to go
 * to it.
 *
 * In a game made with the engine the viewer is ed_script.c's instead:
 * the project's scripts as text, to change.
 *
 * The opcodes and their operand shapes are life_ops.c's. Jumps are word
 * offsets from the word after them, as life.c reads them; the listing
 * shows targets as @offset.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "life.h"
#include "pak.h"
#include "text.h"
#include "world.h"
#include "editor/ed_ui.h"
#include "editor/life_ops.h"
#include "editor/project.h"
#include "editor/writer.h"

enum { MAX_LINES = 2048, LINE_BYTES = 128 };

/* ---- the listing ---------------------------------------------------------- */

static struct {
    int at;                     /* word offset */
    int depth;
    char text[LINE_BYTES];
} s_lines[MAX_LINES];
static int s_line_count;

static const s16 *s_w;
static int s_len, s_pos, s_bad;

static int word(void)
{
    if (s_pos >= s_len) {
        s_bad = 1;
        return 0;
    }
    return s_w[s_pos++];
}

static void put(char *out, size_t size, const char *fmt, int v)
{
    size_t n = strlen(out);

    if (n < size) {
        snprintf(out + n, size - n, fmt, v);
    }
}

static void puts_(char *out, size_t size, const char *text)
{
    size_t n = strlen(out);

    if (n < size) {
        snprintf(out + n, size - n, "%s", text);
    }
}

static void expression(char *out, size_t size)
{
    int op = word(), extra;

    if (s_bad) {
        return;
    }
    if (op == -1) {
        put(out, size, " %d", word());
        return;
    }
    if (op == 0) {
        int v = word();

        put(out, size, " V%d", v);
        if (g_vars != NULL && v >= 0 && (u32)v < g_vars_size / 2) {
            put(out, size, "=%d", g_vars[v]);
        }
        return;
    }
    puts_(out, size, " ");
    if (op & 0x8000) {
        put(out, size, "o%d.", word());
    }
    puts_(out, size, life_var_text(op & 0x7fff));
    extra = life_var_extra(op & 0x7fff);
    if (extra < 0) {
        puts_(out, size, "(");
        expression(out, size);
        puts_(out, size, " )");
    } else {
        while (extra-- > 0) {
            put(out, size, "(%d)", word());
        }
    }
}

static void disassemble(const u8 *script, u32 size)
{
    int depth = 0, ends[64], nends = 0;

    s_w = (const s16 *)script;
    s_len = (int)(size / 2);
    s_pos = 0;
    s_bad = 0;
    s_line_count = 0;
    while (s_pos < s_len && s_line_count < MAX_LINES && !s_bad) {
        char *out = s_lines[s_line_count].text;
        size_t room = LINE_BYTES;
        const char *name, *shape, *c;
        int raw;

        while (nends > 0 && ends[nends - 1] <= s_pos) {
            nends--;
            depth--;
        }
        s_lines[s_line_count].at = s_pos;
        s_lines[s_line_count].depth = depth;
        out[0] = '\0';
        raw = word();
        if (raw & 0x8000) {
            put(out, room, "o%d.", word());
        }
        if (!life_op_lookup(raw & 0x7fff, &name, &shape)) {
            put(out, room, "?%d", raw & 0x7fff);
            s_line_count++;
            break;
        }
        puts_(out, room, name);
        for (c = shape; *c != '\0' && !s_bad; c++) {
            switch (*c) {
            case 'w':
                put(out, room, " %d", word());
                break;
            case 'e':
                expression(out, room);
                break;
            case 'j': {
                int off = word();
                int target = s_pos + off;

                put(out, room, " -> @%d", target);
                if (raw >= 4 && raw <= 9 && nends < 64 && target > s_pos) {
                    ends[nends++] = target;     /* IF_xx: the body runs to the target */
                    depth++;
                }
                break;
            }
            case 'M': {
                int n = word(), i;

                for (i = 0; i < n && !s_bad; i++) {
                    put(out, room, " %d", word());
                }
                {
                    int off = word();
                    put(out, room, " -> @%d", s_pos + off);
                }
                break;
            }
            case 'T': {
                int n = word(), i;

                put(out, room, " [%d]", n);
                for (i = 0; i < n * 2 && !s_bad; i++) {
                    word();
                }
                break;
            }
            case 'L': {
                int n = word(), i;

                put(out, room, " [%d]", n);
                for (i = 0; i < n && !s_bad; i++) {
                    expression(out, room);
                }
                break;
            }
            default:
                break;
            }
        }
        s_line_count++;
    }
}

/* Lists every script and counts those that do not end exactly at their
 * length (the shapes' check, --stage=life-check). */
int ed_life_check(int verbose)
{
    struct pak pak;
    int count = 0, bad = 0, i;

    if (pak_open(&pak, "LISTLIFE.PAK")) {
        count = pak_entry_count(&pak);
        pak_close(&pak);
    }
    for (i = 0; i < count; i++) {
        u32 size = 0;
        u8 *script = pak_load("LISTLIFE.PAK", i, &size);

        if (script == NULL || size == 0) {
            if (script != NULL) {
                mem_free(script);
            }
            continue;
        }
        disassemble(script, size);
        if (s_bad || s_pos != s_len) {
            bad++;
            if (verbose) {
                printf("life %d: stops at word %d of %d: %s\n", i, s_pos, s_len,
                       s_line_count > 0 ? s_lines[s_line_count - 1].text : "");
            }
        }
        mem_free(script);
    }
    printf("life-check: %d scripts, %d do not list to their end\n", count, bad);
    return bad;
}

/* ---- the viewer ----------------------------------------------------------- */

static int s_count;
static int s_entry;
static int s_loaded = -1;
static int s_first;
static int s_line;
static int s_size;
static int s_object = -1;       /* the object Enter last went to */
static int s_script_first;
static int s_user_row, s_user_first;
static int s_users[256];        /* the objects that run the script */
static int s_user_count;
static struct ed_textarea s_area;       /* the script as text */
static int *s_line_at;                  /* each text line's word, or -1 */
static int s_text_lines;
static unsigned s_draws;
static struct ed_linked s_linked;
static struct ed_textarea s_track;
static int s_track_shown = -1;

void ed_life_show(int script)
{
    s_entry = script;
    s_object = -1;
    ed_list_follow(&s_entry);
    ed_show(&ed_view_life);
}

static void life_open(void)
{
    struct pak pak;

    s_count = 0;
    if (pak_open(&pak, "LISTLIFE.PAK")) {
        s_count = pak_entry_count(&pak);
        pak_close(&pak);
    }
    s_loaded = -1;
}

static s16 var_value(int v)
{
    return g_vars != NULL && v >= 0 && (u32)v < g_vars_size / 2 ? g_vars[v] : 0;
}

/* The script as text (life_text.c), its variables at their values. Kept
 * where it was scrolled to: the values are read again as the game runs. */
static void text_load(void)
{
    u32 size = 0;
    u8 *script = pak_load("LISTLIFE.PAK", s_entry, &size);
    char *text = NULL;
    int first = s_area.first;
    size_t cursor = s_area.cursor;

    free(s_line_at);
    s_line_at = NULL;
    s_text_lines = 0;
    s_size = (int)size;
    if (script != NULL) {
        life_text_values(var_value);
        text = life_disassemble_lines(script, size, &s_line_at, &s_text_lines);
        life_text_values(NULL);
        mem_free(script);
    }
    ed_textarea_set(&s_area, text != NULL ? text : "; no such script\n");
    free(text);
    if (s_loaded == s_entry) {
        s_area.first = first;
        s_area.cursor = cursor < strlen(s_area.text) ? cursor : 0;
    }
}

static void load(void)
{
    if (s_loaded == s_entry) {
        if (++s_draws % 10 == 0) {
            text_load();        /* the values as they are now */
        }
        return;
    }
    text_load();
    s_loaded = s_entry;
    s_line = s_first = 0;
}

/* Enter: the next object of the current room that has a life. */
static void next_object(void)
{
    int i, n = g_object_count;

    for (i = 1; i <= n; i++) {
        int k = (s_object + i + n) % n;
        struct world_object *o = object_get(k);

        if (o != NULL && o->life >= 0 && o->room == g_cur_room && o->actor >= 0) {
            s_object = k;
            s_entry = o->life;
            return;
        }
    }
}

static int is_project(void)
{
    return game_is_project() && project_dir() != NULL;
}

static void life_key(int sc)
{
    if (is_project()) {
        ed_script_key(sc);
        return;
    }
    switch (sc) {
    case ED_KEY_LEFT: if (s_entry > 0) s_entry--; s_object = -1; break;
    case ED_KEY_RIGHT: if (s_entry < s_count - 1) s_entry++; s_object = -1; break;
    case ED_KEY_ENTER: next_object(); break;
    default: return;
    }
    ed_list_follow(&s_entry);
}

/* Whether the script ran the line the last time it ran (life_ran). */
static int ran(int at)
{
    const u16 *list;
    int n = life_ran((s16)s_entry, &list), i;

    for (i = 0; i < n; i++) {
        if (list[i] == at) {
            return 1;
        }
    }
    return 0;
}

static char mark(int line)
{
    return line < s_text_lines && s_line_at[line] >= 0 && ran(s_line_at[line]) ? '>' : ' ';
}

static const struct world_object *object_at(int index)
{
    return object_get(index);
}

static void track_pane(const struct ed_box *box)
{
    ed_linked_find(&s_linked, s_entry, s_area.text, object_at, g_object_count);
    if (s_linked.count > 0 && s_linked.tracks[s_linked.selected] != s_track_shown) {
        u32 size = 0;
        u8 *track = pak_load("LISTTRAK.PAK", s_linked.tracks[s_linked.selected], &size);
        char *text = track != NULL ? track_disassemble(track, size) : NULL;

        s_track_shown = s_linked.tracks[s_linked.selected];
        ed_textarea_set(&s_track, text != NULL ? text : "; LISTTRAK has no such track\n");
        free(text);
        if (track != NULL) {
            mem_free(track);
        }
    }
    ed_linked_draw(box, &s_linked, &s_track, 0);
}

static const char *object_name(int index)
{
    struct world_object *o = object_get(index);

    return o != NULL && o->found_name >= 0 ? text_get_by_id(o->found_name) : NULL;
}

static void users_find(void)
{
    int i;

    s_user_count = 0;
    for (i = 0; i < g_object_count && s_user_count < (int)(sizeof(s_users) / sizeof(s_users[0])); i++) {
        struct world_object *o = object_get(i);

        if (o != NULL && o->life == s_entry) {
            s_users[s_user_count++] = i;
        }
    }
}

static void script_row(int index, char *out, size_t size)
{
    int i, users = 0;

    for (i = 0; i < g_object_count; i++) {
        struct world_object *o = object_get(i);

        users += o != NULL && o->life == index;
    }
    snprintf(out, size, "LIFE %3d  %s", index, users > 0 ? "in use" : "");
}

static void user_row(int index, char *out, size_t size)
{
    int k = s_users[index];
    struct world_object *o = object_get(k);
    const char *nm = object_name(k);

    snprintf(out, size, "%c o%-3d room %-3d %s", k == s_object ? '>' : ' ', k,
             o != NULL ? o->room : -1, nm != NULL ? nm : "");
}

static void life_close(void)
{
    if (is_project()) {
        ed_script_close();
    }
}

static void life_draw(void)
{
    struct ed_box listing, scripts, users;
    char line[160];

    if (is_project()) {
        ed_script_draw(5);
        return;
    }
    s16 y, split = (s16)(ed_top() + 320);
    int entry = s_entry;

    load();
    ed_clear(g_ed.dim);
    listing.x1 = 0;
    listing.y1 = ed_top();
    listing.x2 = (s16)(ed_width() - 1);
    listing.y2 = (s16)(split - 1);
    scripts.x1 = 0;
    scripts.y1 = (s16)(split + 1);
    scripts.x2 = 199;
    scripts.y2 = ed_bottom();
    users.x1 = 201;
    users.y1 = scripts.y1;
    users.x2 = listing.x2;
    users.y2 = scripts.y2;

    listing.x2 = 419;
    {
        struct ed_box track;

        track.x1 = 421;
        track.y1 = listing.y1;
        track.x2 = (s16)(ed_width() - 1);
        track.y2 = listing.y2;
        track_pane(&track);
    }
    snprintf(line, sizeof(line), "LISTLIFE %d of %d, %d bytes", s_entry, s_count, s_size);
    y = ed_panel(&listing, line);
    s_area.readonly = 1;
    s_area.highlight = ed_highlight_script;
    s_area.mark = mark;
    ed_textarea(listing.x1, y, listing.x2, listing.y2, &s_area);

    y = ed_panel(&scripts, "Scripts");
    if (ed_list(scripts.x1, y, scripts.x2, scripts.y2, s_count, &s_entry, &s_script_first,
                script_row)) {
        s_object = -1;
    }

    users_find();
    y = ed_panel(&users, "Objects that run it");
    if (ed_button((s16)(users.x2 - ed_text_width("Next in room") - 8), users.y1, "Next in room")) {
        next_object();
        ed_list_follow(&s_entry);
    }
    s_user_row = 0;
    while (s_user_row < s_user_count && s_users[s_user_row] != s_object) {
        s_user_row++;
    }
    if (ed_list(users.x1, (s16)(y + 3), users.x2, users.y2, s_user_count, &s_user_row,
                &s_user_first, user_row)) {
        s_object = s_users[s_user_row];
    }
    if (s_user_count == 0) {
        ed_text((s16)(users.x1 + 4), (s16)(y + 4), "none", g_ed.grey);
    }
    if (s_entry != entry) {
        s_user_first = 0;
    }
    ed_bars(5, "L/R script  a bar marks what ran last  Enter next object in the room");
}

const struct ed_viewer ed_view_life = {
    "Life", life_open, life_close, life_key, life_draw
};
