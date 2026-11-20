/*
 * ed_highlight.c - colours for the lines of a life script or a track as
 * text (life_text.c, track_text.c), for ed_textarea: control flow (a
 * script's IF_, ELSE, ENDIF, GOTO, SWITCH, CASE, RETURN, END; a track's
 * END, REWIND, STOP, MARK), labels, numbers, variables and objects,
 * comments.
 */

#include <ctype.h>
#include <string.h>

#include "aitd.h"
#include "editor/ed_ui.h"

static const char *const s_script_flow[] = {
    "ELSE", "ENDIF", "GOTO", "SWITCH", "CASE", "MULTI_CASE", "RETURN", "END", NULL
};
static const char *const s_track_flow[] = { "END", "REWIND", "STOP", "MARK", NULL };

static int is_flow(const char *const *names, const char *word, size_t n)
{
    size_t i;

    if (names == s_script_flow && n > 3 && strncmp(word, "IF_", 3) == 0) {
        return 1;
    }
    for (i = 0; names[i] != NULL; i++) {
        if (strlen(names[i]) == n && strncmp(word, names[i], n) == 0) {
            return 1;
        }
    }
    return 0;
}

static int word_char(char c)
{
    return isalnum((unsigned char)c) || c == '_';
}

static void highlight(const char *const *flow, const char *line, size_t n, u8 *colours)
{
    size_t i = 0, k;
    int first = 1;

    memset(colours, g_ed.white, n);
    while (i < n) {
        char c = line[i];

        if (c == ';') {                 /* a comment to the end */
            memset(colours + i, g_ed.grey, n - i);
            return;
        }
        if (c == '@') {                 /* a label, or a jump to one */
            for (k = i + 1; k < n && (isdigit((unsigned char)line[k]) || line[k] == ':'); k++) {
            }
            memset(colours + i, g_ed.label, k - i);
            i = k;
            first = 0;
            continue;
        }
        if (c == 'o' && i + 1 < n && (isdigit((unsigned char)line[i + 1]) || line[i + 1] == '-')) {
            /* oN. in front: another object's */
            for (k = i + 1; k < n && (isdigit((unsigned char)line[k]) || line[k] == '-'); k++) {
            }
            if (k < n && line[k] == '.') {
                memset(colours + i, g_ed.variable, k + 1 - i);
                i = k + 1;
                continue;
            }
        }
        if (isdigit((unsigned char)c) || (c == '-' && i + 1 < n && isdigit((unsigned char)line[i + 1]))) {
            for (k = i + 1; k < n && isdigit((unsigned char)line[k]); k++) {
            }
            memset(colours + i, g_ed.number, k - i);
            i = k;
            first = 0;
            continue;
        }
        if (word_char(c)) {
            for (k = i; k < n && word_char(line[k]); k++) {
            }
            if (first) {
                memset(colours + i, is_flow(flow, line + i, k - i) ? g_ed.flow : g_ed.white, k - i);
            } else {
                memset(colours + i, g_ed.variable, k - i);      /* V3, CHRONO, DIST */
            }
            i = k;
            first = 0;
            continue;
        }
        if (c == '=' ) {                /* a viewer's V3=5 */
            colours[i] = g_ed.grey;
        }
        i++;
    }
}

void ed_highlight_script(const char *line, size_t n, u8 *colours)
{
    highlight(s_script_flow, line, n, colours);
}

void ed_highlight_track(const char *line, size_t n, u8 *colours)
{
    highlight(s_track_flow, line, n, colours);
}
