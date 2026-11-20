/*
 * ed_pict.c - the picture viewer: every entry of ITD_RESS.PAK. A picture
 * (picture.c's sizes) shows in the view at the game's 4:3 shape, in its
 * own palette or, on request, the game's; a bare palette shows as
 * swatches. The side lists the entries, the bottom shows the palette in
 * use and what the entry is.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "pak.h"
#include "picture.h"
#include "raster.h"
#include "editor/ed_ui.h"

static int s_count;
static int s_entry;
static int s_first;
static int s_loaded = -1;
static u32 *s_sizes;            /* every entry's size, read at open */
static u8 *s_pixels;
static int s_is_picture;
static int s_has_palette;
static int s_game_palette;      /* show the picture in the game's palette */
static int s_shown_game = -1;
static u32 s_size;
static u8 s_palette[AITD_PALETTE_BYTES];

static const char *kind(u32 size)
{
    return size >= SCREEN_PIXELS ? "picture" : size == AITD_PALETTE_BYTES ? "palette" : "data";
}

static void pict_open(void)
{
    struct pak pak;
    int i;

    s_count = 0;
    if (pak_open(&pak, "ITD_RESS.PAK")) {
        s_count = pak_entry_count(&pak);
        free(s_sizes);
        s_sizes = calloc((size_t)(s_count > 0 ? s_count : 1), sizeof(*s_sizes));
        for (i = 0; i < s_count && s_sizes != NULL; i++) {
            void *raw = pak_read_entry(&pak, i, &s_sizes[i]);

            if (raw != NULL) {
                mem_free(raw);
            }
        }
        pak_close(&pak);
    }
    if (s_pixels == NULL) {
        s_pixels = malloc(SCREEN_PIXELS);
    }
    s_loaded = -1;
}

static void pict_close(void)
{
    free(s_pixels);
    s_pixels = NULL;
    free(s_sizes);
    s_sizes = NULL;
}

static void load(void)
{
    u8 *raw;

    if ((s_loaded == s_entry && s_shown_game == s_game_palette) || s_pixels == NULL) {
        return;
    }
    s_loaded = s_entry;
    s_shown_game = s_game_palette;
    s_size = s_sizes != NULL && s_entry < s_count ? s_sizes[s_entry] : 0;
    memcpy(s_palette, g_ed_game_palette, sizeof(s_palette));
    memset(s_pixels, 0, SCREEN_PIXELS);
    s_is_picture = s_size >= SCREEN_PIXELS;
    s_has_palette = s_is_picture && picture_load(s_entry, s_pixels, s_palette) == 1;
    if (!s_is_picture && s_size == AITD_PALETTE_BYTES) {
        raw = pak_load("ITD_RESS.PAK", s_entry, &s_size);
        if (raw != NULL) {
            memcpy(s_palette, raw, sizeof(s_palette));
            mem_free(raw);
            s_has_palette = 1;
        }
    }
    ed_use_palette(s_game_palette ? g_ed_game_palette : s_palette);
}

static void pict_key(int sc)
{
    if (sc == ED_KEY_LEFT) {
        sc = ED_KEY_UP;
    } else if (sc == ED_KEY_RIGHT) {
        sc = ED_KEY_DOWN;
    }
    if (ed_list_key(sc, &s_entry, s_count, 10)) {
        return;
    }
    if (sc == ED_KEY_ENTER || sc == ED_KEY_SPACE) {
        s_game_palette ^= 1;
    }
}

static void row(int index, char *out, size_t size)
{
    u32 bytes = s_sizes != NULL ? s_sizes[index] : 0;

    snprintf(out, size, "%3d %7u  %s", index, (unsigned)bytes, kind(bytes));
}

/* The 256 colours on screen, 16 x 16, in the box. */
static void swatches(s16 left, s16 top, s16 cell)
{
    int i;

    for (i = 0; i < 256; i++) {
        s16 x = (s16)(left + (i % 16) * cell), y = (s16)(top + (i / 16) * cell);

        ed_rect(x, y, (s16)(x + cell - 2), (s16)(y + cell - 2), (u8)i);
    }
}

static void pict_draw(void)
{
    struct ed_layout l;
    char line[96];
    s16 y, cell, info;

    load();
    ed_layout(&l);
    ed_clear(g_ed.dim);

    /* the view */
    ed_rect(l.view.x1, l.view.y1, l.view.x2, l.view.y2, g_ed.black);
    if (s_is_picture) {
        ed_blit_scaled(&l.view, s_pixels, (s16)g_screen_width, (s16)g_screen_height);
    } else if (s_size == AITD_PALETTE_BYTES) {
        swatches((s16)(l.view.x1 + 32), (s16)(l.view.y1 + 2), 15);
    } else {
        ed_text((s16)(l.view.x1 + 8), (s16)(l.view.y1 + 8), "not a picture", g_ed.grey);
    }

    /* the entries */
    y = ed_panel(&l.side, "ITD_RESS.PAK");
    ed_list(l.side.x1, y, l.side.x2, l.side.y2, s_count, &s_entry, &s_first, row);

    /* the palette and the entry */
    y = ed_panel(&l.bottom, "Palette");
    cell = (s16)((l.bottom.y2 - y - 4) / 16);
    swatches((s16)(l.bottom.x1 + 4), (s16)(y + 3), cell);
    info = (s16)(l.bottom.x1 + 16 * cell + 16);
    snprintf(line, sizeof(line), "entry %d of %d", s_entry, s_count);
    ed_text(info, (s16)(y + 4), line, g_ed.white);
    snprintf(line, sizeof(line), "%u bytes, %s", (unsigned)s_size,
             s_is_picture ? (s_has_palette ? "picture with palette" : "picture")
             : kind(s_size));
    ed_text(info, (s16)(y + 4 + ed_line()), line, g_ed.grey);
    if (s_is_picture) {
        ed_check(info, (s16)(y + 4 + 3 * ed_line()), "Show in the game's palette", &s_game_palette);
    }

    ed_bars(0, "Up/Dn entry  Enter game palette  Tab next  F10 back");
}

const struct ed_viewer ed_view_pictures = {
    "Images", pict_open, pict_close, pict_key, pict_draw
};
