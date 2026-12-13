/*
 * game.h - per-title configuration.
 *
 * WAITD3.EXE is one build of an engine that also shipped as Alone in the
 * Dark 1 and 2, Jack in the Dark and Time Gate: Knight's Chase (DOS, and a
 * Windows SVGA build named KNIGHTS). Everything that differs between the
 * titles is described here so the core tests a property, never a game.
 *
 * Facts come from the binaries where they are available and from the
 * shipped data sets (data/<GAME>/).
 */

#ifndef AITD_GAME_H
#define AITD_GAME_H

#include <stddef.h>

#include "aitd.h"

enum game_id {
    GAME_UNKNOWN = 0,
    GAME_AITD1,
    GAME_JACK,      /* Jack in the Dark */
    GAME_AITD2,
    GAME_AITD3,
    GAME_TIMEGATE   /* Time Gate: Knight's Chase, DOS or Windows (KNIGHTS) */
};

/* Where a floor's rooms and cameras live. */
enum floor_layout {
    FLOOR_ETAGE_BLOB,   /* ETAGE##.PAK: entry 0 all rooms, entry 1 all cameras,
                           each a u32 offset table (AITD1, AITD2, Jack) */
    FLOOR_SAL_CAM,      /* SAL##.PAK one room per entry, CAM##.PAK one camera
                           per entry (AITD3) */
    FLOOR_ETAGE_CAMSAL  /* ETAGE##.PAK one room per entry, CAMSAL##.PAK one
                           camera per entry (Time Gate) */
};

/* How the masks drawn over actors are stored. */
enum mask_layout {
    MASK_COVER_ZONES,   /* none: the camera's cover polygons (AITD1) */
    MASK_PAK,           /* MASK##.PAK, one entry per camera (AITD2, Jack, AITD3) */
    MASK_SLOT_FILES,    /* MK<floor><camera>00.PAK, ten slots per viewed
                           room (Time Gate DOS) */
    MASK_CAMERA_INDEXED,/* CAMERA##.PAK entry 0 indexes, per camera, the
                           picture, a light table and the mask slots that
                           follow it (Time Gate for Windows, TG320.EX_
                           0x4146d1) */
    MASK_NONE
};

/* Where a camera background takes its palette from. */
enum palette_source {
    PALETTE_GLOBAL,     /* ITD_RESS entry 3, one for the whole game (AITD1) */
    PALETTE_CAMERA_6BIT,/* after the pixels, 0..63 VGA levels (AITD2, Jack) */
    PALETTE_CAMERA_8BIT /* after the pixels, 0..255 (AITD3, Time Gate) */
};

/* How the ITD_RESS font stores its glyphs. */
enum font_format {
    FONT_GLYPH_RECORDS, /* a record and a byte bitmap per glyph (WAITD3, Time Gate) */
    FONT_BITMAP         /* one 1 bit strip and a width table (AITD1, AITD2, Jack,
                           DOS AITD3) */
};

/* Menu presentation: the title menu, and the escape menu and save screens
 * in the game. */
enum menu_style {
    MENU_STYLE_PICTURE, /* ITD_RESS picture and four text rows (AITD3) */
    MENU_STYLE_FRAMED,  /* a sprite frame and three text rows (AITD1, AITD2,
                           Jack) */
    MENU_STYLE_RING     /* seven icons around a medallion (Time Gate,
                           TG320.EX_ 0x405f6b) */
};

/* Inventory screen layout. */
enum inventory_style {
    INVENTORY_DIMMED,   /* the game dimmed under a picture with sprite frames
                           (AITD3, 0x40f1c3) */
    INVENTORY_PICTURE,  /* ITD_RESS 14 + inventory type, a sprite (AITD2) */
    INVENTORY_FRAMED,   /* three sprite frames over the game (AITD1, Jack) */
    INVENTORY_ICONS,    /* objects in a round window, action icons in two
                           columns (Time Gate, TG320.EX_ 0x4015d0) */
    INVENTORY_NONE
};

/* Where MUSIC takes its tunes from. */
enum music_source {
    MUSIC_CD,           /* CD audio tracks (AITD3, the CD releases of AITD1
                           and AITD2) */
    MUSIC_ADLIB,        /* LISTMUS.PAK, Infogrames' AdLib format (AITD1, AITD2,
                           Jack) */
    MUSIC_MIDI,         /* WINMUS.PAK, standard MIDI files (Time Gate for
                           Windows, TG320.EX_ 0x42085a) */
    MUSIC_TG_DOS        /* MUSIC.PAK of the DOS Time Gate */
};

/* Raw life opcode and variable numbering. */
enum life_dialect {
    LIFE_DIALECT_AITD1, /* its own order, see lifemap.c */
    LIFE_DIALECT_AITD2  /* AITD2, Jack, AITD3, Time Gate: the life_op values */
};

struct game_profile {
    enum game_id id;
    const char *name;
    const char *marker_file;        /* only this title ships it */

    int screen_width;
    int screen_height;
    const char *resolution_dir;     /* overlay folder searched first, or NULL */

    enum floor_layout floor_layout;
    const char *room_prefix;        /* "ETAGE" or "SAL" */
    const char *camera_prefix;      /* CAM / CAMSAL, unused for ETAGE blobs */
    const char *background_prefix;  /* "CAMERA" */
    int camera_view_size;           /* bytes per viewed room in a camera */
    int background_header;          /* bytes before the pixels: 4 in AITD3 */
    enum palette_source palette_source;
    const u8 *palette_overlay;      /* 16 interface colours put over the
                                       camera palette, or NULL */

    enum mask_layout mask_layout;

    int object_size;                /* OBJETS.ITD record: 52 or 54 */
    int defines_words;              /* DEFINES.ITD length in words */
    enum life_dialect life_dialect;

    int font_entry;                 /* ITD_RESS entries */
    int frame_entry;                /* the window frame sprites */
    int font_spacing;
    int hyb_frame;                  /* frame_entry is a HYB sprite bank (AITD3);
                                       the older titles use 16 bit offset sprites */

    const char *sample_pak;         /* LISTSAMP or SAMPLES, without .PAK */

    /* Messages at the foot of the screen: the lowest line at `y`, drawn
     * in `colour`, which steps up by one every `fade_step` after
     * `fade_after`, gone after `life`. Counted in timer ticks, or in drawn
     * frames when `per_frame` (AITD3 0x41b154, Time Gate TG320.EX_
     * 0x40a858, AITD1 from the data). */
    struct message_style {
        int colour, fade_after, fade_step, life, per_frame, y;
    } message;

    /* PLAY_SEQUENCE files: a name per number, or "AN<n>.PAK" when NULL. */
    const char *const *sequence_names;
    int sequence_count;

    const char *const *intro_movies;  /* Smacker films before the menu, or NULL */
    /* Title specific start-up (boot.c), or NULL: instead of the intro
     * floor, when the menu times out, before a new game (0 cancels). */
    void (*boot_intro)(void);
    void (*boot_attract)(void);
    int (*boot_new_game)(void);
    enum menu_style menu_style;
    enum inventory_style inventory_style;
    int menu_palette;               /* ITD_RESS palette (768 bytes) or
                                       picture whose palette the framed menu
                                       shows, -1 to keep the current one */
    enum music_source music_source;
    const char *music_pak;
    int menu_music;                 /* tune under the main menu, -1: none */

    /* game_run arguments for a new game and for the intro (-1: none). */
    int start_floor, start_room;
    int intro_floor, intro_room;

    enum font_format font_format;

    int skip_title_menu;            /* straight into the game (Jack): the
                                       menu style still draws the escape
                                       menu and the save screens */
};

/* Chooses a profile by probing the data directory. AITD_GAME overrides the
 * probe with one of: aitd1, jack, aitd2, aitd3, timegate. AITD_RES selects
 * the Windows Time Gate resolution, 320 or 640 (default 640, a
 * 640 x 400 game screen). */
const struct game_profile *game_detect(void);

/* Whether the data folder holds a game made with the engine (PROJECT.INI,
 * editor/project.c): it runs as Alone in the Dark 3 with the project's
 * name and start, no intro, menu or music. */
int game_is_project(void);

/* The profile in force. NULL before game_detect has run. */
const struct game_profile *game_current(void);

const struct game_profile *game_profile_by_id(enum game_id id);

/* Shorthand for game_current()->id. */
enum game_id game_id(void);

/* Builds a numbered asset name, e.g. ("SAL", 3) -> "SAL03.PAK". */
void game_build_room_name(const char *prefix, int index, char *out, size_t out_size);

#endif /* AITD_GAME_H */
