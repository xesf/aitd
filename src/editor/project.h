/*
 * project.h - a game made with the engine (project.c): its sources, a new
 * one from the starter kit, and the data the engine reads built from them.
 */

#ifndef AITD_PROJECT_H
#define AITD_PROJECT_H

#include <stddef.h>

/* Makes a project in `dir` from the starter kit: one floor, one room, one
 * camera and a player who walks. 0, with project_error, on failure. */
int project_new(const char *dir);

/* Builds the engine's files into dir/build. 0, with project_error, on
 * failure. */
int project_pack(const char *dir);

const char *project_error(void);

/* PROJECT.INI of the data folder, when it holds a project: its name and
 * where a new game starts. 0 when the folder holds no project. */
int project_settings(char *name, size_t name_size, int *start_floor, int *start_room);

#endif /* AITD_PROJECT_H */
