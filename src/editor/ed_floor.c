/*
 * ed_floor.c - the project floor the editor's viewers change together:
 * the floor the game is on, read from the project's floorNN.txt, kept
 * with its changes until it is saved or reverted, and built and played
 * (project.c).
 */

#include <stdio.h>
#include <stdlib.h>

#include "aitd.h"
#include "game.h"
#include "world.h"
#include "editor/ed_ui.h"
#include "editor/project.h"

static struct project_floor *s_floor;
static int s_number = -1;
static int s_dirty;
static int s_generation;
static char s_status[200];

static void load(void)
{
    const char *dir = project_dir();

    s_status[0] = '\0';
    s_dirty = 0;
    s_generation++;
    if (dir == NULL) {
        return;
    }
    if (s_floor == NULL && (s_floor = malloc(sizeof(*s_floor))) == NULL) {
        return;
    }
    if (!project_floor_load(dir, g_cur_floor, s_floor)) {
        snprintf(s_status, sizeof(s_status), "%s", project_error());
        free(s_floor);
        s_floor = NULL;
        return;
    }
    s_number = g_cur_floor;
}

struct project_floor *ed_floor(void)
{
    if (!game_is_project() || project_dir() == NULL) {
        return NULL;
    }
    if (s_floor == NULL || s_number != g_cur_floor) {
        load();
    }
    return s_floor;
}

int ed_floor_generation(void)
{
    return s_generation;
}

void ed_floor_changed(void)
{
    s_dirty = 1;
}

int ed_floor_dirty(void)
{
    return s_dirty;
}

const char *ed_floor_status(void)
{
    return s_status;
}

int ed_floor_save(void)
{
    const char *dir = project_dir();

    if (dir == NULL || s_floor == NULL || !project_floor_save(dir, s_number, s_floor)) {
        snprintf(s_status, sizeof(s_status), "Not saved: %s", project_error());
        return 0;
    }
    s_dirty = 0;
    snprintf(s_status, sizeof(s_status), "Saved floor%02d.txt", s_number);
    return 1;
}

void ed_floor_build_and_play(void)
{
    if (!ed_floor_save()) {
        return;
    }
    if (!project_pack(project_dir())) {
        snprintf(s_status, sizeof(s_status), "Not built: %s", project_error());
        return;
    }
    snprintf(s_status, sizeof(s_status), "Built and reloaded floor %d", s_number);
    ed_game_reload();
}

void ed_floor_revert(void)
{
    load();
}

/* Save, Build and play, Revert, in a column from x, y; the y under them. */
s16 ed_floor_buttons(s16 x, s16 y)
{
    if (ed_button(x, y, "Save")) {
        ed_floor_save();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Build and play")) {
        ed_floor_build_and_play();
    }
    y = (s16)(y + ed_widget_height() + 4);
    if (ed_button(x, y, "Revert")) {
        ed_floor_revert();
    }
    return (s16)(y + ed_widget_height() + 4);
}
