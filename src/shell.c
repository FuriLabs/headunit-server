/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "shell.h"

#include <glib.h>

#define COLOR_BG 0x10151d
#define COLOR_CARD 0x202b39
#define COLOR_BUTTON 0x2d3c4d
#define COLOR_TEXT 0xf2f5f8
#define COLOR_DIM 0xa3b3c4
#define COLOR_ACCENT 0x75c9f5

#define LIGHT_BG 0xe8eef3
#define LIGHT_CARD 0xffffff
#define LIGHT_BUTTON 0xdce6ef
#define LIGHT_TEXT 0x172536
#define LIGHT_DIM 0x4e6377
#define LIGHT_ACCENT 0x12649b

typedef enum {
    PAGE_HOME,
    PAGE_MEDIA,
    PAGE_NAVIGATION,
    PAGE_SETTINGS
} shell_page;

typedef enum {
    ACTION_HOME,
    ACTION_MEDIA,
    ACTION_NAVIGATION,
    ACTION_SETTINGS,
    ACTION_PREVIOUS,
    ACTION_PLAY,
    ACTION_NEXT,
    ACTION_THEME
} shell_action;

typedef struct {
    int x;
    int y;
    int w;
    int h;
    const char *label;
    shell_action action;
} shell_button;

typedef struct {
    shell_page page;
    gboolean light;
    gboolean playing;
    int track;
    int focus;
    int pressed;
    char status[48];
} shell_state;

struct shell {
    GMutex lock;
    shell_state state;
};

static const shell_button dock[] = {
    { 24, 644, 155, 60, "Home", ACTION_HOME },
    { 195, 644, 155, 60, "Media", ACTION_MEDIA },
    { 366, 644, 190, 60, "Navigation", ACTION_NAVIGATION },
    { 572, 644, 155, 60, "Settings", ACTION_SETTINGS }
};

static const shell_button home_buttons[] = {
    { 884, 270, 104, 70, "Prev", ACTION_PREVIOUS },
    { 1004, 270, 112, 70, "Play", ACTION_PLAY },
    { 1132, 270, 104, 70, "Next", ACTION_NEXT }
};

static const shell_button media_buttons[] = {
    { 540, 390, 180, 84, "Previous", ACTION_PREVIOUS },
    { 740, 390, 180, 84, "Play", ACTION_PLAY },
    { 940, 390, 180, 84, "Next", ACTION_NEXT }
};

static const shell_button settings_buttons[] = {
    { 64, 210, 330, 86, "Light theme", ACTION_THEME }
};

static const char *tracks[] = {
    "Demo track 1",
    "Demo track 2",
    "Demo track 3"
};

static int
page_buttons(shell_page page, const shell_button **buttons)
{
    switch (page) {
    case PAGE_HOME:
        *buttons = home_buttons;
        return G_N_ELEMENTS(home_buttons);
    case PAGE_MEDIA:
        *buttons = media_buttons;
        return G_N_ELEMENTS(media_buttons);
    case PAGE_SETTINGS:
        *buttons = settings_buttons;
        return G_N_ELEMENTS(settings_buttons);
    default:
        *buttons = NULL;
        return 0;
    }
}

static const shell_button *
get_button(shell_page page, int index)
{
    const shell_button *buttons;
    int count = page_buttons(page, &buttons);

    if (index < 0)
        return NULL;
    if (index < (int)G_N_ELEMENTS(dock))
        return &dock[index];

    index -= G_N_ELEMENTS(dock);
    return index < count ? &buttons[index] : NULL;
}

static int
button_count(shell_page page)
{
    const shell_button *buttons;
    return G_N_ELEMENTS(dock) + page_buttons(page, &buttons);
}

static int
hit_button(shell_page page, int x, int y)
{
    for (int i = 0; i < button_count(page); i++) {
        const shell_button *button = get_button(page, i);
        if (x >= button->x && x < button->x + button->w &&
            y >= button->y && y < button->y + button->h)
            return i;
    }

    return -1;
}

static void
activate(shell_state *state, int index)
{
    const shell_button *button = get_button(state->page, index);
    if (!button)
        return;

    switch (button->action) {
    case ACTION_HOME:
        state->page = PAGE_HOME;
        break;
    case ACTION_MEDIA:
        state->page = PAGE_MEDIA;
        break;
    case ACTION_NAVIGATION:
        state->page = PAGE_NAVIGATION;
        break;
    case ACTION_SETTINGS:
        state->page = PAGE_SETTINGS;
        break;
    case ACTION_PREVIOUS:
        state->track = (state->track + G_N_ELEMENTS(tracks) - 1) % G_N_ELEMENTS(tracks);
        break;
    case ACTION_PLAY:
        state->playing = !state->playing;
        break;
    case ACTION_NEXT:
        state->track = (state->track + 1) % G_N_ELEMENTS(tracks);
        break;
    case ACTION_THEME:
        state->light = !state->light;
        break;
    }
}

Shell *
shell_new(void)
{
    Shell *shell = g_new0(Shell, 1);
    g_mutex_init(&shell->lock);
    shell->state.pressed = -1;
    shell_set_status(shell, "LOCAL PREVIEW");
    return shell;
}

void
shell_free(Shell *shell)
{
    if (!shell)
        return;

    g_mutex_clear(&shell->lock);
    g_free(shell);
}

void
shell_set_status(Shell *shell, const char *status)
{
    g_mutex_lock(&shell->lock);
    g_strlcpy(shell->state.status, status, sizeof shell->state.status);
    g_mutex_unlock(&shell->lock);
}

void
shell_touch(Shell *shell, headunit_touch_action action, int x, int y)
{
    g_mutex_lock(&shell->lock);
    shell_state *state = &shell->state;
    int hit = hit_button(state->page, x, y);

    if (action == HEADUNIT_TOUCH_DOWN) {
        state->pressed = hit;
        if (hit >= 0)
            state->focus = hit;
    } else if (action == HEADUNIT_TOUCH_UP) {
        if (hit >= 0 && hit == state->pressed)
            activate(state, hit);
        state->pressed = -1;
    }

    g_mutex_unlock(&shell->lock);
}

void
shell_key(Shell *shell, uint32_t keycode, int down)
{
    if (!down)
        return;

    g_mutex_lock(&shell->lock);
    shell_state *state = &shell->state;
    int count = button_count(state->page);

    switch (keycode) {
    case 3: /* Home */
    case 4: /* Back */
        state->page = PAGE_HOME;
        state->focus = 0;
        break;
    case 19: /* Up */
    case 21: /* Left */
        state->focus = (state->focus + count - 1) % count;
        break;
    case 20: /* Down */
    case 22: /* Right */
        state->focus = (state->focus + 1) % count;
        break;
    case 23: /* D-pad center */
    case 62: /* Space */
    case 66: /* Enter */
        activate(state, state->focus);
        break;
    }

    state->pressed = -1;
    g_mutex_unlock(&shell->lock);
}

static void
set_color(cairo_t *cr, unsigned color)
{
    cairo_set_source_rgb(cr, ((color >> 16) & 255) / 255.0,
                         ((color >> 8) & 255) / 255.0,
                         (color & 255) / 255.0);
}

static void
rounded_rect(cairo_t *cr, double x, double y, double w, double h,
             double r, unsigned color)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, G_PI * 1.5);
    cairo_close_path(cr);
    set_color(cr, color);
    cairo_fill(cr);
}

static void
text(cairo_t *cr, double x, double y, double size, unsigned color,
     const char *label, gboolean bold)
{
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                           bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
    set_color(cr, color);
    cairo_move_to(cr, x, y);
    cairo_show_text(cr, label);
}

static void
center_text(cairo_t *cr, double x, double y, double size, unsigned color,
            const char *label)
{
    cairo_text_extents_t extents;
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
    cairo_text_extents(cr, label, &extents);
    text(cr, x - extents.x_bearing - extents.width / 2,
         y - extents.y_bearing - extents.height / 2, size, color, label, FALSE);
}

static void
draw_map(cairo_t *cr, const shell_state *state, int x, int y, int w, int h)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;

    rounded_rect(cr, x, y, w, h, 24, card);
    cairo_save(cr);
    cairo_rectangle(cr, x + 24, y + 24, w - 48, h - 48);
    cairo_clip(cr);
    set_color(cr, state->light ? LIGHT_BUTTON : COLOR_BUTTON);
    cairo_set_line_width(cr, 1);
    for (int i = x + 48; i < x + w; i += 64) {
        cairo_move_to(cr, i, y + 24);
        cairo_line_to(cr, i, y + h - 24);
    }
    for (int i = y + 48; i < y + h; i += 64) {
        cairo_move_to(cr, x + 24, i);
        cairo_line_to(cr, x + w - 24, i);
    }
    cairo_stroke(cr);
    cairo_restore(cr);
    rounded_rect(cr, x + w / 2 - 180, y + h / 2 - 70, 360, 140, 18, card);
    center_text(cr, x + w / 2, y + h / 2 - 20, 40, fg, "Navigation");
    center_text(cr, x + w / 2, y + h / 2 + 30, 24, dim, "Map not connected");
}

static void
draw_home(cairo_t *cr, const shell_state *state)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;

    draw_map(cr, state, 16, 16, 832, 608);
    rounded_rect(cr, 864, 16, 400, 360, 24, card);
    text(cr, 888, 60, 24, dim, "MEDIA / DEMO", TRUE);
    text(cr, 888, 132, 34, fg, tracks[state->track], TRUE);
    text(cr, 888, 184, 26, accent, state->playing ? "Playing (demo)" : "Paused (demo)", FALSE);
    text(cr, 888, 226, 20, dim, "No audio backend connected", FALSE);
    rounded_rect(cr, 864, 392, 400, 232, 24, card);
    text(cr, 888, 444, 24, dim, "MESSAGES", TRUE);
    text(cr, 888, 510, 30, fg, "Not connected", FALSE);
    text(cr, 888, 552, 22, dim, "Messaging coming later", FALSE);
}

static void
draw_media(cairo_t *cr, const shell_state *state)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned button = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;

    rounded_rect(cr, 16, 16, 1248, 608, 24, card);
    text(cr, 64, 90, 38, fg, "Media", TRUE);
    rounded_rect(cr, 64, 160, 400, 400, 24, button);
    center_text(cr, 264, 360, 38, accent, "DEMO");
    text(cr, 540, 226, 48, fg, tracks[state->track], TRUE);
    text(cr, 540, 286, 28, dim, state->playing ? "Playing (demo)" : "Paused (demo)", FALSE);
    text(cr, 540, 334, 24, dim, "No audio backend connected", FALSE);
}

static void
draw_settings(cairo_t *cr, const shell_state *state)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;

    rounded_rect(cr, 16, 16, 1248, 608, 24, card);
    text(cr, 64, 90, 38, fg, "Settings", TRUE);
    text(cr, 64, 158, 26, dim, "Appearance", FALSE);
    text(cr, 64, 390, 26, dim, "headunit-server / development shell", FALSE);
    text(cr, 64, 440, 24, dim, "Settings are not saved yet.", FALSE);
}

static void
draw_button(cairo_t *cr, const shell_state *state, int index)
{
    const shell_button *button = get_button(state->page, index);
    unsigned fill = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned accent = state->light ? LIGHT_ACCENT : COLOR_ACCENT;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    const char *label = button->label;

    if (button->action == ACTION_PLAY && state->playing)
        label = "Pause";
    if (button->action == ACTION_THEME && state->light)
        label = "Dark theme";

    if (index == state->focus)
        rounded_rect(cr, button->x - 3, button->y - 3, button->w + 6,
                     button->h + 6, 17, accent);
    if (index == state->pressed) {
        fill = accent;
        fg = state->light ? LIGHT_CARD : COLOR_BG;
    }

    rounded_rect(cr, button->x, button->y, button->w, button->h, 14, fill);
    center_text(cr, button->x + button->w / 2, button->y + button->h / 2,
                24, fg, label);
}

void
shell_render(Shell *shell, cairo_surface_t *surface)
{
    g_mutex_lock(&shell->lock);
    shell_state state = shell->state;
    g_mutex_unlock(&shell->lock);

    cairo_t *cr = cairo_create(surface);
    cairo_scale(cr, cairo_image_surface_get_width(surface) / (double)SHELL_WIDTH,
                cairo_image_surface_get_height(surface) / (double)SHELL_HEIGHT);
    set_color(cr, state.light ? LIGHT_BG : COLOR_BG);
    cairo_paint(cr);

    switch (state.page) {
    case PAGE_HOME:
        draw_home(cr, &state);
        break;
    case PAGE_MEDIA:
        draw_media(cr, &state);
        break;
    case PAGE_NAVIGATION:
        draw_map(cr, &state, 16, 16, 1248, 608);
        break;
    case PAGE_SETTINGS:
        draw_settings(cr, &state);
        break;
    }

    for (int i = 0; i < button_count(state.page); i++)
        draw_button(cr, &state, i);

    GDateTime *now = g_date_time_new_now_local();
    char *clock = g_date_time_format(now, "%H:%M");
    unsigned fg = state.light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state.light ? LIGHT_DIM : COLOR_DIM;
    text(cr, 752, 683, 21, dim, state.status, FALSE);
    text(cr, 1142, 686, 32, fg, clock, TRUE);
    g_free(clock);
    g_date_time_unref(now);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
}
