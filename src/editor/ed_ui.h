/*
 * ed_ui.h - what the editor's viewers share: the viewer interface, keys,
 * colours picked from the palette on screen, and text and list drawing in
 * an 8 x 8 font (ed_ui.c).
 */

#ifndef AITD_ED_UI_H
#define AITD_ED_UI_H

#include "aitd.h"

/* A key press as the viewers see it: the scancode (PC set 1), repeated
 * while the key is held. */
enum {
    ED_KEY_UP = 0xc8,
    ED_KEY_DOWN = 0xd0,
    ED_KEY_LEFT = 0xcb,
    ED_KEY_RIGHT = 0xcd,
    ED_KEY_PGUP = 0xc9,
    ED_KEY_PGDN = 0xd1,
    ED_KEY_HOME = 0xc7,
    ED_KEY_END = 0xcf,
    ED_KEY_ENTER = 0x1c,
    ED_KEY_SPACE = 0x39,
    ED_KEY_MINUS = 0x0c,
    ED_KEY_PLUS = 0x0d         /* the = / + key */
};

struct ed_viewer {
    const char *name;
    void (*open)(void);         /* NULL: nothing to load */
    void (*close)(void);        /* NULL: nothing to free */
    void (*key)(int scancode);
    void (*draw)(void);         /* draws the whole screen, under the bars */
};

extern const struct ed_viewer ed_view_game;
extern const struct ed_viewer ed_view_vars;
extern const struct ed_viewer ed_view_rooms;
extern const struct ed_viewer ed_view_cameras;
extern const struct ed_viewer ed_view_masks;
extern const struct ed_viewer ed_view_objects;
extern const struct ed_viewer ed_view_tracks;
extern const struct ed_viewer ed_view_sounds;
extern const struct ed_viewer ed_view_check;
extern const struct ed_viewer ed_view_pictures;
extern const struct ed_viewer ed_view_models;
extern const struct ed_viewer ed_view_fonts;
extern const struct ed_viewer ed_view_texts;
extern const struct ed_viewer ed_view_life;

/* The game under the editor (editor.c): whether it runs, run or stop it,
 * run it for one frame. Only the Game viewer, the first, runs it. */
int ed_running(void);
void ed_run(int on);
void ed_step(void);
/* Switches to the viewer after this frame. */
void ed_show(const struct ed_viewer *viewer);
/* Reloads the game's floor from its files (after a build) and runs one
 * frame of it in the Game viewer; with `restart`, the objects, variables
 * and texts too, and the game goes back to its start room. */
void ed_game_reload(int restart);
/* The project floor the viewers change together (ed_floor.c): NULL when
 * the game is not a project or its floor file does not read. A viewer
 * calls ed_floor_changed after changing it; the generation counts the
 * loads, so a viewer knows to drop its selection. */
struct project_floor *ed_floor(void);
int ed_floor_generation(void);
void ed_floor_changed(void);
int ed_floor_dirty(void);
const char *ed_floor_status(void);
int ed_floor_save(void);
void ed_floor_build_and_play(void);
/* Makes the next Build and play start the game again (after a change the
 * game reads only when it starts, such as a track). */
void ed_floor_restart_next(void);
/* Deletes camera c of the floor, renumbers the cameras after it with
 * their pictures and masks (backgrounds/NN_MM...), puts its own files in
 * backgrounds/deleted, and saves the floor; 0 when it cannot. */
int ed_floor_delete_camera(int c);
void ed_floor_revert(void);
/* The bitmap of mask k of camera c (64000 bytes, 1 where it covers),
 * read when first asked for; changed bitmaps are written by
 * ed_floor_save. A mask is added for a room, or deleted. */
u8 *ed_floor_mask(int c, int k);
void ed_floor_mask_changed(int c, int k);
int ed_floor_mask_add(int c, int room);
void ed_floor_mask_delete(int c, int k);
/* The project's objects (objects.txt) and texts (texts.txt), changed
 * with the floor and saved with it; NULL when not a project. */
enum { ED_OBJECTS_MAX = 1024 };
struct world_object *ed_objects(int *count);
int ed_object_add(const struct world_object *like);
void ed_objects_changed(void);
struct wr_text_table *ed_texts(void);
/* The project's font (font.png): glyphs of cw x ch, a byte a pixel, for
 * characters 32 to 255; resizing keeps each glyph's top left. */
u8 *ed_font(int *cw, int *ch);
void ed_font_resize(int cw, int ch);
void ed_font_changed(void);
void ed_texts_changed(void);
/* Save, Build and play and Revert buttons from x, y; the y under them. */
s16 ed_floor_buttons(s16 x, s16 y);
/* The models viewer of a project (ed_anims.c): bodies and key frames. */
void ed_project_models_draw(int tab);
void ed_project_models_key(int scancode);
void ed_project_models_close(void);
/* The texts and font viewers of a project (ed_ptext.c), on tab `tab`. */
void ed_project_texts_draw(int tab);
void ed_project_texts_key(int scancode);
void ed_project_font_draw(int tab);
void ed_project_font_key(int scancode);
/* The life viewer of a project (ed_script.c): drawn on tab `tab`. */
void ed_script_draw(int tab);
void ed_script_key(int scancode);
void ed_script_close(void);
/* Opens the life viewer on a script. */
void ed_life_show(int script);

/* The viewers in their order on the top bar (ed_ui.c). */
extern const struct ed_viewer *const g_ed_viewers[];
extern const int g_ed_viewer_count;

/* Colours of the palette on screen nearest to the editor's own. */
struct ed_colours {
    u8 black, white, grey, dim, accent, select;
    u8 flow, label, number, variable;   /* scripts: control flow, labels, ... */
};

extern struct ed_colours g_ed;

/* The palette the editor found on screen (the game's or the menu's). */
extern u8 g_ed_game_palette[AITD_PALETTE_BYTES];

/* Sets the palette on screen and picks the editor's colours from it. */
void ed_use_palette(const u8 *palette);

/* The editor's screen, 640 x 480. It opens only on hosts that can show
 * it (platform_video_set_mode). */
enum { ED_WIDTH = 640, ED_HEIGHT = 480 };
s16 ed_width(void);
s16 ed_height(void);

/* A rectangle of the screen, both corners inside. */
struct ed_box {
    s16 x1, y1, x2, y2;
};

/* The areas between the bars: `view` shows a game frame at 320 x 240 (its
 * 4:3 shape), `side` is beside it, `bottom` under both, and `top` is view
 * and side together. A viewer uses the ones it needs. */
struct ed_layout {
    struct ed_box view, side, bottom, top;
};

void ed_layout(struct ed_layout *out);

/* The top bar (the viewers' tabs, the current one lit) and the bottom
 * bar (the viewer's help); the space between is ed_top()..ed_bottom().
 * A click on a tab is kept for the editor (ed_tab_clicked). */
void ed_bars(int current, const char *help);
/* The tab clicked in this frame's bars, or -1; reading it clears it. */
int ed_tab_clicked(void);
s16 ed_top(void);
s16 ed_bottom(void);
s16 ed_line(void);              /* height of a line of text */

void ed_clear(u8 colour);
/* Copies a width x height picture to x, y, cut to the screen. */
void ed_blit(s16 x, s16 y, const u8 *pixels, s16 width, s16 height);
/* Stretches a width x height picture over the box, nearest pixel. */
void ed_blit_scaled(const struct ed_box *box, const u8 *pixels, s16 width, s16 height);
void ed_rect(s16 x1, s16 y1, s16 x2, s16 y2, u8 colour);
/* The editor's 8 x 8 font (ed_font8.c): characters 32..126. */
extern const u8 g_ed_font8[95][8];

void ed_text(s16 x, s16 y, const char *text, u8 colour);
s16 ed_text_width(const char *text);

/* The title's own font, for the game's text (accents and all). */
void ed_text_game(s16 x, s16 y, const char *text, u8 colour);
s16 ed_text_game_width(const char *text);
s16 ed_line_game(void);

/* A scrolling list of `count` rows in x1..x2, y1..y2: `row` writes the
 * text of a row. A click selects a row, the wheel scrolls, and a click
 * or drag in the scroll bar on the right jumps. After a list key moves
 * *selected, the list scrolls to keep it in view. Returns 1 when a click
 * changed *selected. */
int ed_list(s16 x1, s16 y1, s16 x2, s16 y2, int count, int *selected, int *first,
            void (*row)(int index, char *out, size_t size));

/* Makes the list of *selected scroll to it in its next frame, after the
 * selection moved some other way than a list key. */
void ed_list_follow(int *selected);

/* Moves a selection for a list key; returns 1 when the key was a list key. */
int ed_list_key(int scancode, int *selected, int count, int page);

/* ---- mouse and widgets (ed_widget.c) ---------------------------------- */

/* The mouse as this frame sees it, in screen pixels: the left button down
 * (held), just pressed or released, the right button just pressed, wheel
 * notches (up positive). A widget that takes the press or the wheel
 * clears it. `captured`: an open drop-down has the pointer. */
struct ed_mouse {
    s16 x, y;
    int held, pressed, released, right, wheel, captured;
};

extern struct ed_mouse g_ed_mouse;

/* Reads the mouse; once per frame, after the input poll. */
void ed_input_frame(void);

int ed_hover(s16 x1, s16 y1, s16 x2, s16 y2);
/* A left press in the box: takes it and returns 1. */
int ed_click(s16 x1, s16 y1, s16 x2, s16 y2);
/* The wheel's notches over the box, taken; 0 elsewhere. */
int ed_wheel(s16 x1, s16 y1, s16 x2, s16 y2);

/* A one pixel outline. */
void ed_frame(s16 x1, s16 y1, s16 x2, s16 y2, u8 colour);
/* Clears the box, with a title strip when title is not NULL; returns the
 * first row under the strip. */
s16 ed_panel(const struct ed_box *box, const char *title);

/* The height of a button, a field, a number and a drop-down. */
s16 ed_widget_height(void);
/* Returns 1 when clicked. */
int ed_button(s16 x, s16 y, const char *label);
/* Toggles *value on a click; returns 1 when it did. */
int ed_check(s16 x, s16 y, const char *label, int *value);
/* label [-] value [+]: the arrows and the wheel step it, a sideways drag
 * on the value changes it a step every 4 pixels; kept in min..max.
 * Returns 1 when it changed. */
int ed_number(s16 x, s16 y, const char *label, int *value, int min, int max, int step);
/* A line of text: a click gives it the keyboard; Enter or Escape gives it
 * back, Backspace and Delete erase. Returns 1 in the frame Enter is
 * pressed in it. */
int ed_field(s16 x, s16 y, s16 width, char *text, size_t size);
/* Gives a key to the field that has the keyboard; 1 when one took it. */
int ed_focus_key(int scancode);
int ed_focused(void);
/* A drop-down list of items: a click opens it, the wheel over it steps.
 * The choice made in the open list lands in *selected during
 * ed_overlays, so the viewer sees it in the next frame. */
int ed_choice(s16 x, s16 y, s16 width, const char *const *items, int count, int *selected);
/* A text of many lines to edit: a click gives it the keyboard, and then
 * it takes every key (Escape gives the keyboard back): the arrows, Home,
 * End, PgUp, PgDn, Enter, Backspace, Delete, Tab (two spaces) and the
 * characters. The wheel scrolls it. `changed` is set when the text
 * changes and left for the caller to clear; `error_line` (from 1) is lit. */
struct ed_textarea {
    char *text;                 /* malloc'd, NUL terminated */
    size_t capacity;
    size_t cursor;              /* a byte offset */
    int first;                  /* the first line shown */
    int error_line;
    int changed;
    int readonly;               /* the keys move the cursor only */
    /* a colour for each of the line's n characters, or NULL: all white */
    void (*highlight)(const char *line, size_t n, u8 *colours);
    /* a character for the gutter before line n (from 0), or NULL */
    char (*mark)(int line);
};
void ed_textarea_set(struct ed_textarea *t, const char *text);
void ed_textarea(s16 x1, s16 y1, s16 x2, s16 y2, struct ed_textarea *t);
/* The colours of a line of a life script or a track (ed_highlight.c). */
void ed_highlight_script(const char *line, size_t n, u8 *colours);
void ed_highlight_track(const char *line, size_t n, u8 *colours);

/* The tracks a life script goes with (ed_linked.c): those of the objects
 * that run it, in track mode 3, and those its MOVE 3 <n> start. */
enum { ED_LINKED_MAX = 32 };
struct ed_linked {
    int tracks[ED_LINKED_MAX], count, selected;
};
struct world_object;
void ed_linked_find(struct ed_linked *l, int script, const char *text,
                    const struct world_object *(*object)(int index), int objects);
/* The pane: the selected track's text, read only, < and > to go through
 * them, and with can_edit an Edit in Tracks button. Returns 1 when
 * another track was chosen, 2 for Edit in Tracks. */
int ed_linked_draw(const struct ed_box *box, struct ed_linked *l, struct ed_textarea *area,
                   int can_edit);
/* The tracks viewer with track n chosen (a project's). */
void ed_tracks_show(int n);

/* Draws the open drop-down over the screen; last thing in a frame. */
void ed_overlays(void);

#endif /* AITD_ED_UI_H */
