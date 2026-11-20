/*
 * ed_check.c - the check viewer: a project's sources checked as
 * --stage=project-check does (project_check.c), the errors first and then
 * the warnings, with where each one is. It checks when it opens and when
 * Check again is clicked; the files are the saved ones, so it saves the
 * floor, objects and texts first.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "game.h"
#include "editor/ed_ui.h"
#include "editor/project.h"

enum { MAX_LINES = 512 };

static struct line {
    int error;
    char text[200];
} s_lines[MAX_LINES];
static int s_count, s_errors, s_warnings, s_row, s_first, s_checked;

static void collect(int error, const char *where, const char *what, void *user)
{
    (void)user;
    if (s_count < MAX_LINES) {
        s_lines[s_count].error = error;
        snprintf(s_lines[s_count].text, sizeof(s_lines[s_count].text), "%s: %s", where, what);
        s_count++;
    }
}

static int by_kind(const void *a, const void *b)
{
    return ((const struct line *)b)->error - ((const struct line *)a)->error;
}

static void run_check(void)
{
    if (ed_floor() != NULL && ed_floor_dirty()) {
        ed_floor_save();        /* the check reads the files */
    }
    s_count = 0;
    s_errors = project_check(project_dir(), collect, NULL, &s_warnings);
    /* errors first; a stable order within each kind */
    {
        int i, j;

        for (i = 1; i < s_count; i++) {
            for (j = i; j > 0 && by_kind(&s_lines[j - 1], &s_lines[j]) > 0; j--) {
                struct line t = s_lines[j];

                s_lines[j] = s_lines[j - 1];
                s_lines[j - 1] = t;
            }
        }
    }
    s_checked = 1;
}

static void row(int index, char *out, size_t size)
{
    snprintf(out, size, "%s %s", s_lines[index].error ? "error  " : "warning", s_lines[index].text);
}

static void check_draw(void)
{
    struct ed_layout l;
    struct ed_box list;
    s16 y, x;
    char title[80];

    ed_layout(&l);
    ed_clear(g_ed.dim);
    if (!game_is_project() || project_dir() == NULL) {
        ed_text(8, (s16)(ed_top() + 8), "A game made with the engine is checked here;", g_ed.white);
        ed_text(8, (s16)(ed_top() + 8 + ed_line()), "this is not one (docs/projects.md).",
                g_ed.white);
        ed_bars(13, "Tab next  F10 back");
        return;
    }
    if (!s_checked) {
        run_check();
    }
    list.x1 = 0;
    list.x2 = (s16)(ed_width() - 1);
    list.y1 = ed_top();
    list.y2 = (s16)(ed_bottom() - ed_widget_height() - 6);
    snprintf(title, sizeof(title), "%d error%s, %d warning%s", s_errors, s_errors == 1 ? "" : "s",
             s_warnings, s_warnings == 1 ? "" : "s");
    y = ed_panel(&list, title);
    ed_list(list.x1, y, list.x2, list.y2, s_count, &s_row, &s_first, row);
    if (s_count == 0) {
        ed_text(4, (s16)(y + 4), "Nothing to tell: every name the project uses is there.",
                g_ed.grey);
    }
    x = 4;
    y = (s16)(list.y2 + 4);
    if (ed_button(x, y, "Check again")) {
        run_check();
    }
    if (ed_button((s16)(x + 104), y, "Build and play") && s_errors == 0) {
        ed_floor_build_and_play();
    }
    ed_text((s16)(x + 232), (s16)(y + 2), s_errors > 0 ? "errors stop the build" : ed_floor_status(),
            g_ed.accent);
    ed_bars(13, "what the project names and has not  F10 back");
}

static void check_open(void)
{
    s_checked = 0;
}

static void check_key(int sc)
{
    ed_list_key(sc, &s_row, s_count, 10);
}

const struct ed_viewer ed_view_check = {
    "Check", check_open, NULL, check_key, check_draw
};
