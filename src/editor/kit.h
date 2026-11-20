/*
 * kit.h - the starter kit: original data for a new game (kit.c).
 */

#ifndef AITD_KIT_H
#define AITD_KIT_H

#include "aitd.h"
#include "editor/writer.h"

/* The palette's shade ramps: 16 entries each from KIT_RAMP_BASE. */
enum {
    KIT_GREY, KIT_WALL, KIT_CRATE, KIT_SKIN, KIT_SHIRT, KIT_TROUSERS, KIT_HAIR, KIT_FLOOR,
    KIT_RAMPS,
    KIT_RAMP_BASE = 16
};

/* The 1 bit font (docs/formats.md, "Text and fonts") of characters 32 to
 * 255: from glyphs of cw x ch pixels, a byte each (1 lit), glyph after
 * glyph; or the kit's, the editor's 8 x 8 font. kit_font_cells gives the
 * kit's glyphs (KIT_FONT_CHARS * 8 * 8 bytes). */
enum { KIT_FONT_CHARS = 224 };
void kit_font_build(struct wbuf *out, const u8 *cells, int cw, int ch);
void kit_font_cells(u8 *cells);
void kit_font(struct wbuf *out);
/* 256 colours, 6 bit values. */
void kit_palette(u8 *out);
/* A figure on seven bones, its feet at the origin, facing -z. */
void kit_body(struct wbuf *out);
void kit_anim_stand(struct wbuf *out);
/* A walk of four frames; `stride` units a cycle, negative backwards. */
void kit_anim_walk(struct wbuf *out, int stride);

/* The camera angles (1024 a turn) from x, y, z towards tx, ty, tz. */
void kit_aim(s16 x, s16 y, s16 z, s16 tx, s16 ty, s16 tz, s16 *alpha, s16 *beta);

/* What a background shows, in the frame of the room the camera is set up
 * in: the camera as world_setup_camera sets it (angles, position, z
 * offset, focal x and y), the floor's x1 x2 z1 z2, and the boxes. */
struct kit_scene {
    s16 camera[9];
    s16 floor[4];
    int box_count;
    s16 boxes[256][6];
    int ramps[256];
};

/* 320 x 200 pixels in kit_palette's colours. `owner`, when not NULL, gets
 * for each pixel the box that shows there (its index), or 255 for the
 * floor and nothing. */
void kit_background(u8 *pixels, u8 *owner, const struct kit_scene *scene);

/* A mask of the pixels of `owner` that are `id` (draw.c's MASK_PAK
 * layout); 0 when there are none. */
int kit_mask(struct wbuf *out, const u8 *owner, int id);

/* Sound and music of the kit's own: a WAVE file of 8 bit mono PCM, a
 * step for the walk, and a short tune as a General MIDI file. */
void kit_wav(struct wbuf *out, const u8 *pcm, u32 n, u32 rate);
void kit_sound_step(struct wbuf *out);
void kit_music_tune(struct wbuf *out);

/* The in-game menu's screen, 320 x 200, and its 6 bit palette. */
void kit_menu_picture(u8 *pixels, u8 *palette);
/* The window frame sprites (ITD_RESS 0, frame.c): corners, sides, the
 * plate under the middle and the inventory's arrows, in the interface
 * colours 1..3. */
enum { KIT_FRAME_SPRITES = 11 };
void kit_frame_bank(struct wbuf *out);

#endif /* AITD_KIT_H */
