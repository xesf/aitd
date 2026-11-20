/*
 * png.h - PNG pictures in and out (png.c).
 */

#ifndef AITD_PNG_H
#define AITD_PNG_H

#include "aitd.h"
#include "editor/writer.h"

/* The picture as 8 bit RGB triples, malloc'd; NULL with a reason in
 * *error when it cannot be read. */
u8 *png_decode(const u8 *data, u32 size, int *width, int *height, const char **error);

/* An 8 bit RGB PNG of the picture. */
void png_encode(struct wbuf *out, const u8 *rgb, int width, int height);

#endif /* AITD_PNG_H */
