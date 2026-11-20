/*
 * ed_widget.c - the editor's mouse and widgets.
 *
 * The widgets are immediate: a viewer calls them from its draw function
 * every frame, with the value they show and change, and they draw
 * themselves and answer the mouse in the same call. Nothing is kept
 * between frames but what one widget at a time needs: the text field
 * that has the keyboard, the number being dragged, the open drop-down.
 *
 * ed_input_frame reads the mouse once per frame, after the input poll. A
 * widget that takes a press clears it, so a press reaches one widget. An
 * open drop-down takes the mouse over its list before the frame's widgets
 * see it, and ed_overlays draws it last, over them.
 */

#include <stdio.h>
#include <string.h>

#include "aitd.h"
#include "menu.h"
#include "raster.h"
#include "subsystems.h"
#include "editor/ed_ui.h"

enum {
    KEY_BACKSPACE = 0x0e,
    KEY_DELETE = 0xd3,
    KEY_ESC = 0x01,
    CHOICE_ROWS = 12
};

struct ed_mouse g_ed_mouse;

static s16 s_last_held;

static char *s_focus;           /* the text field that has the keyboard */
static size_t s_focus_size;
static char *s_entered;         /* the field Enter was pressed in */

static int *s_drag;             /* the number being dragged */
static int s_drag_start, s_drag_x;

static int *s_choice;           /* the open drop-down */
static const char *const *s_choice_items;
static int s_choice_count, s_choice_first;
static struct ed_box s_choice_box;

static int inside(const struct ed_box *b, s16 x, s16 y)
{
    return x >= b->x1 && x <= b->x2 && y >= b->y1 && y <= b->y2;
}

void ed_input_frame(void)
{
    s16 held = g_mouse_held;

    g_ed_mouse.x = g_mouse_x;
    g_ed_mouse.y = g_mouse_y;
    g_ed_mouse.held = held & 1;
    g_ed_mouse.pressed = (held & 1) && !(s_last_held & 1);
    g_ed_mouse.released = !(held & 1) && (s_last_held & 1);
    g_ed_mouse.right = (held & 2) && !(s_last_held & 2);
    g_ed_mouse.wheel = g_mouse_wheel;
    g_ed_mouse.captured = 0;
    g_mouse_wheel = 0;
    s_last_held = held;
    if (!g_ed_mouse.held) {
        s_drag = NULL;
    }
    /* An open drop-down owns the mouse over its list, and a press anywhere
     * else closes it. */
    if (s_choice != NULL) {
        if (inside(&s_choice_box, g_ed_mouse.x, g_ed_mouse.y)) {
            g_ed_mouse.captured = 1;
        } else if (g_ed_mouse.pressed) {
            s_choice = NULL;
            g_ed_mouse.pressed = 0;
        }
    }
    if (g_ed_mouse.pressed && s_focus != NULL) {
        s_focus = NULL;     /* a field that is clicked again takes it back */
    }
}

int ed_hover(s16 x1, s16 y1, s16 x2, s16 y2)
{
    struct ed_box b = { x1, y1, x2, y2 };

    return !g_ed_mouse.captured && inside(&b, g_ed_mouse.x, g_ed_mouse.y);
}

int ed_click(s16 x1, s16 y1, s16 x2, s16 y2)
{
    if (g_ed_mouse.pressed && ed_hover(x1, y1, x2, y2)) {
        g_ed_mouse.pressed = 0;
        return 1;
    }
    return 0;
}

int ed_wheel(s16 x1, s16 y1, s16 x2, s16 y2)
{
    int w = g_ed_mouse.wheel;

    if (w != 0 && ed_hover(x1, y1, x2, y2)) {
        g_ed_mouse.wheel = 0;
        return w;
    }
    return 0;
}

/* ---- drawing ----------------------------------------------------------- */

void ed_frame(s16 x1, s16 y1, s16 x2, s16 y2, u8 colour)
{
    ed_rect(x1, y1, x2, y1, colour);
    ed_rect(x1, y2, x2, y2, colour);
    ed_rect(x1, y1, x1, y2, colour);
    ed_rect(x2, y1, x2, y2, colour);
}

s16 ed_panel(const struct ed_box *box, const char *title)
{
    ed_rect(box->x1, box->y1, box->x2, box->y2, g_ed.black);
    if (title == NULL) {
        return box->y1;
    }
    ed_rect(box->x1, box->y1, box->x2, (s16)(box->y1 + ed_line() - 1), g_ed.dim);
    ed_text((s16)(box->x1 + 3), (s16)(box->y1 + 1), title, g_ed.grey);
    return (s16)(box->y1 + ed_line());
}

/* ---- widgets ----------------------------------------------------------- */

s16 ed_widget_height(void)
{
    return (s16)(ed_line() + 2);
}

int ed_button(s16 x, s16 y, const char *label)
{
    s16 x2 = (s16)(x + ed_text_width(label) + 7), y2 = (s16)(y + ed_widget_height() - 1);
    int hot = ed_hover(x, y, x2, y2);

    ed_rect(x, y, x2, y2, hot ? g_ed.select : g_ed.dim);
    ed_frame(x, y, x2, y2, g_ed.grey);
    ed_text((s16)(x + 4), (s16)(y + 2), label, g_ed.white);
    return ed_click(x, y, x2, y2);
}

int ed_check(s16 x, s16 y, const char *label, int *value)
{
    s16 box = (s16)(ed_line() - 2), y2 = (s16)(y + ed_widget_height() - 1);
    s16 x2 = (s16)(x + box + 4 + ed_text_width(label));

    ed_frame(x, (s16)(y + 2), (s16)(x + box - 1), (s16)(y + 1 + box), g_ed.grey);
    if (*value) {
        ed_rect((s16)(x + 2), (s16)(y + 4), (s16)(x + box - 3), (s16)(y + box - 1), g_ed.accent);
    }
    ed_text((s16)(x + box + 4), (s16)(y + 2), label,
            ed_hover(x, y, x2, y2) ? g_ed.accent : g_ed.white);
    if (ed_click(x, y, x2, y2)) {
        *value = !*value;
        return 1;
    }
    return 0;
}

static int clamp(int v, int min, int max)
{
    return v < min ? min : v > max ? max : v;
}

/* label [-] value [+]: the arrows step it, the wheel over it steps it,
 * dragging the value sideways changes it a step every 4 pixels. */
int ed_number(s16 x, s16 y, const char *label, int *value, int min, int max, int step)
{
    char text[24];
    s16 h = ed_widget_height(), lx = (s16)(x + ed_text_width(label) + (label[0] ? 4 : 0));
    s16 vx1 = (s16)(lx + 16), vx2 = (s16)(vx1 + 8 * 7 + 3);
    s16 y2 = (s16)(y + h - 1);
    int old = *value, w;

    ed_text(x, (s16)(y + 2), label, g_ed.grey);
    if (ed_button(lx, y, "-")) {
        *value -= step;
    }
    ed_rect(vx1, y, vx2, y2, s_drag == value ? g_ed.select : g_ed.dim);
    snprintf(text, sizeof(text), "%d", *value);
    ed_text((s16)(vx2 - 3 - ed_text_width(text)), (s16)(y + 2), text, g_ed.white);
    if (ed_button((s16)(vx2 + 1), y, "+")) {
        *value += step;
    }
    if (ed_click(vx1, y, vx2, y2)) {
        s_drag = value;
        s_drag_start = *value;
        s_drag_x = g_ed_mouse.x;
    }
    if (s_drag == value) {
        *value = s_drag_start + (g_ed_mouse.x - s_drag_x) / 4 * step;
    }
    w = ed_wheel(x, y, (s16)(vx2 + 12), y2);
    *value = clamp(*value + w * step, min, max);
    return *value != old;
}

static char key_char(int sc, int shift)
{
    static const char lower[] =
        "\0\0" "1234567890-=" "\0\0" "qwertyuiop[]" "\0\0" "asdfghjkl;'`" "\0\\" "zxcvbnm,./";
    static const char upper[] =
        "\0\0" "!@#$%^&*()_+" "\0\0" "QWERTYUIOP{}" "\0\0" "ASDFGHJKL:\"~" "\0|" "ZXCVBNM<>?";

    if (sc == 0x39) {
        return ' ';
    }
    if (sc <= 0 || sc >= (int)sizeof(lower) - 1) {
        return 0;
    }
    return shift ? upper[sc] : lower[sc];
}

int ed_focus_key(int sc)
{
    size_t n;
    char c;

    if (s_focus == NULL) {
        return 0;
    }
    n = strlen(s_focus);
    if (sc == ED_KEY_ENTER) {
        s_entered = s_focus;
        s_focus = NULL;
    } else if (sc == KEY_ESC) {
        s_focus = NULL;
    } else if (sc == KEY_BACKSPACE) {
        if (n > 0) {
            s_focus[n - 1] = '\0';
        }
    } else if (sc == KEY_DELETE) {
        s_focus[0] = '\0';
    } else if ((c = key_char(sc, g_key_run)) != 0 && n + 1 < s_focus_size) {
        s_focus[n] = c;
        s_focus[n + 1] = '\0';
    }
    return 1;
}

int ed_focused(void)
{
    return s_focus != NULL;
}

int ed_field(s16 x, s16 y, s16 width, char *text, size_t size)
{
    s16 x2 = (s16)(x + width - 1), y2 = (s16)(y + ed_widget_height() - 1);
    int focused = s_focus == text;
    size_t n = strlen(text), fit = (size_t)((width - 6) / 8);
    const char *shown = n >= fit && fit > 0 ? text + n - fit + 1 : text;

    if (ed_click(x, y, x2, y2)) {
        s_focus = text;
        s_focus_size = size;
        focused = 1;
    }
    ed_rect(x, y, x2, y2, focused ? g_ed.select : g_ed.dim);
    ed_frame(x, y, x2, y2, focused ? g_ed.accent : g_ed.grey);
    raster_set_clip((s16)(x + 1), y, (s16)(x2 - 1), y2);
    ed_text((s16)(x + 3), (s16)(y + 2), shown, g_ed.white);
    if (focused && (timer_get_ms() / 50) % 2 == 0) {
        s16 cx = (s16)(x + 3 + ed_text_width(shown));

        ed_rect(cx, (s16)(y + 2), (s16)(cx + 1), (s16)(y2 - 2), g_ed.accent);
    }
    raster_reset_clip();
    if (s_entered == text) {
        s_entered = NULL;
        return 1;
    }
    return 0;
}

int ed_choice(s16 x, s16 y, s16 width, const char *const *items, int count, int *selected)
{
    s16 x2 = (s16)(x + width - 1), y2 = (s16)(y + ed_widget_height() - 1);
    int hot = ed_hover(x, y, x2, y2), w;
    int old = *selected;

    ed_rect(x, y, x2, y2, hot || s_choice == selected ? g_ed.select : g_ed.dim);
    ed_frame(x, y, x2, y2, g_ed.grey);
    raster_set_clip((s16)(x + 1), y, (s16)(x2 - 10), y2);
    if (*selected >= 0 && *selected < count) {
        ed_text((s16)(x + 3), (s16)(y + 2), items[*selected], g_ed.white);
    }
    raster_reset_clip();
    ed_text((s16)(x2 - 8), (s16)(y + 2), "v", g_ed.grey);
    if (ed_click(x, y, x2, y2) && count > 0) {
        int rows = count < CHOICE_ROWS ? count : CHOICE_ROWS;

        s_choice = selected;
        s_choice_items = items;
        s_choice_count = count;
        s_choice_first = clamp(*selected - rows / 2, 0, count - rows);
        s_choice_box.x1 = x;
        s_choice_box.x2 = x2;
        s_choice_box.y1 = (s16)(y2 + 1);
        s_choice_box.y2 = (s16)(y2 + rows * ed_line() + 2);
        if (s_choice_box.y2 >= ed_height()) {    /* no room under it: open upwards */
            s_choice_box.y2 = (s16)(y - 1);
            s_choice_box.y1 = (s16)(y - rows * ed_line() - 2);
        }
    }
    w = ed_wheel(x, y, x2, y2);
    if (w != 0 && count > 0) {
        *selected = clamp(*selected - w, 0, count - 1);
    }
    return *selected != old;
}

void ed_overlays(void)
{
    const struct ed_box *b = &s_choice_box;
    int rows, i;

    if (s_choice == NULL) {
        return;
    }
    rows = (b->y2 - b->y1 - 1) / ed_line();
    if (inside(b, g_ed_mouse.x, g_ed_mouse.y)) {
        s_choice_first = clamp(s_choice_first - g_ed_mouse.wheel, 0, s_choice_count - rows);
        g_ed_mouse.wheel = 0;
    }
    ed_rect(b->x1, b->y1, b->x2, b->y2, g_ed.black);
    ed_frame(b->x1, b->y1, b->x2, b->y2, g_ed.accent);
    raster_set_clip((s16)(b->x1 + 1), b->y1, (s16)(b->x2 - 1), b->y2);
    for (i = 0; i < rows && s_choice_first + i < s_choice_count; i++) {
        int index = s_choice_first + i;
        s16 y = (s16)(b->y1 + 1 + i * ed_line());
        int hot = inside(b, g_ed_mouse.x, g_ed_mouse.y) && g_ed_mouse.y >= y
                  && g_ed_mouse.y < y + ed_line();

        if (hot || index == *s_choice) {
            ed_rect((s16)(b->x1 + 1), y, (s16)(b->x2 - 1), (s16)(y + ed_line() - 1),
                    hot ? g_ed.select : g_ed.dim);
        }
        ed_text((s16)(b->x1 + 3), (s16)(y + 1), s_choice_items[index],
                index == *s_choice ? g_ed.accent : g_ed.white);
        if (hot && g_ed_mouse.pressed) {
            *s_choice = index;
            g_ed_mouse.pressed = 0;
            s_choice = NULL;
            break;
        }
    }
    raster_reset_clip();
}
