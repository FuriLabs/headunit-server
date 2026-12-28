/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "applet/widgets.h"
#include "applet/settings.h"

#include <pango/pangocairo.h>

void
set_color(cairo_t *cr, unsigned color)
{
    cairo_set_source_rgb(cr, ((color >> 16) & 255) / 255.0,
                         ((color >> 8) & 255) / 255.0,
                         (color & 255) / 255.0);
}

void
rounded_path(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, G_PI * 1.5);
    cairo_close_path(cr);
}

void
rounded_rect(cairo_t *cr, double x, double y, double w, double h,
             double r, unsigned color)
{
    rounded_path(cr, x, y, w, h, r);
    set_color(cr, color);
    cairo_fill(cr);
}

void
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

static PangoLayout *
notification_layout(cairo_t *cr, int width, double size, const char *label, gboolean bold)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_new();
    pango_font_description_set_family(font, "Sans");
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    pango_font_description_set_weight(font, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);

    pango_layout_set_text(layout, label, -1);
    pango_layout_set_single_paragraph_mode(layout, TRUE);

    /* Count display characters including combining marks and joined emoji as a single grapheme cluster. */
    int count, characters = 0;
    const PangoLogAttr *attrs = pango_layout_get_log_attrs_readonly(layout, &count);
    for (int i = 1; i < count - 1; i++) {
        if (attrs[i].is_cursor_position && ++characters == NOTIFICATION_TEXT_LIMIT) {
            const char *end = g_utf8_offset_to_pointer(label, i);
            g_autofree char *shortened = g_strdup_printf("%.*s...", (int)(end - label), label);
            pango_layout_set_text(layout, shortened, -1);
            break;
        }
    }

    pango_layout_set_width(layout, width * PANGO_SCALE);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    return layout;
}

void
notification_label(cairo_t *cr, double x, double y, int width, double size,
                   unsigned color, const char *label, gboolean bold)
{
    if (width <= 0 || !*label)
        return;

    PangoLayout *layout = notification_layout(cr, width, size, label, bold);
    set_color(cr, color);
    cairo_move_to(cr, x, y - (double)pango_layout_get_baseline(layout) / PANGO_SCALE);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

void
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

void
weather_icon(cairo_t *cr, const char *icon, double x, double y, double size, unsigned color)
{
    gboolean clear = strstr(icon, "clear") != NULL;
    gboolean night = strstr(icon, "night") != NULL;
    gboolean rain = strstr(icon, "showers") || strstr(icon, "rain");
    gboolean snow = strstr(icon, "snow") != NULL;
    gboolean storm = strstr(icon, "storm") != NULL;
    gboolean fog = strstr(icon, "fog") != NULL;

    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, size / 100, size / 100);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 5);

    if (clear || strstr(icon, "few") || !*icon) {
        cairo_save(cr);
        if (!clear) {
            cairo_translate(cr, 17, -16);
            cairo_scale(cr, 0.76, 0.76);
        }

        if (night) {
            set_color(cr, color);
            cairo_move_to(cr, 8, -36);
            cairo_curve_to(cr, -51, -27, -32, 54, 25, 28);
            cairo_line_to(cr, 36, 15);
            cairo_curve_to(cr, -2, 27, -18, -12, 8, -36);
            cairo_fill(cr);
        } else {
            set_color(cr, color == COLOR_TEXT ? 0xffcf65 : color);
            cairo_arc(cr, 0, 0, 24, 0, 2 * G_PI);
            cairo_fill(cr);
            for (int i = 0; i < 8; i++) {
                cairo_move_to(cr, 0, -34);
                cairo_line_to(cr, 0, -43);
                cairo_rotate(cr, G_PI / 4);
            }

            cairo_stroke(cr);
        }
        cairo_restore(cr);
    }

    if (!clear) {
        set_color(cr, color);
        cairo_move_to(cr, -24, 17);
        cairo_curve_to(cr, -48, 17, -49, -15, -28, -18);
        cairo_curve_to(cr, -22, -45, 16, -45, 21, -17);
        cairo_curve_to(cr, 47, -20, 50, 17, 26, 17);
        cairo_close_path(cr);
        cairo_fill(cr);

        if (storm) {
            cairo_move_to(cr, 0, 12);
            cairo_line_to(cr, -12, 32);
            cairo_line_to(cr, 0, 32);
            cairo_line_to(cr, -5, 48);
            cairo_line_to(cr, 15, 24);
            cairo_line_to(cr, 3, 24);
            cairo_line_to(cr, 10, 12);
            cairo_fill(cr);
        } else if (fog) {
            cairo_move_to(cr, -28, 26);
            cairo_line_to(cr, 28, 26);
            cairo_move_to(cr, -19, 36);
            cairo_line_to(cr, 19, 36);
            cairo_stroke(cr);
        } else if (rain || snow) {
            for (int i = -1; i <= 1; i++) {
                if (snow) {
                    cairo_arc(cr, i * 21, i ? 28 : 36, 4, 0, 2 * G_PI);
                    cairo_fill(cr);
                } else {
                    cairo_move_to(cr, i * 21 + 3, 26);
                    cairo_line_to(cr, i * 21 - 3, 39);
                    cairo_stroke(cr);
                }
            }
        }
    }

    cairo_restore(cr);
}

static void
transport(cairo_t *cr, shell_action action, gboolean playing)
{
    if (action == ACTION_PLAY) {
        if (playing) {
            rounded_path(cr, -13, -16, 9, 32, 3);
            rounded_path(cr, 4, -16, 9, 32, 3);
        } else {
            cairo_move_to(cr, -10, -17);
            cairo_line_to(cr, 17, 0);
            cairo_line_to(cr, -10, 17);
            cairo_close_path(cr);
        }

        cairo_fill(cr);
    } else {
        int d = action == ACTION_NEXT ? 1 : -1;
        cairo_set_line_width(cr, 5);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_move_to(cr, -6 * d, -13);
        cairo_line_to(cr, 7 * d, 0);
        cairo_line_to(cr, -6 * d, 13);
        cairo_stroke(cr);
    }
}

char *
format_clock(int minutes, gboolean clock_12h)
{
    int hour = minutes / 60;
    if (!clock_12h)
        return g_strdup_printf("%02d:%02d", hour, minutes % 60);

    return g_strdup_printf("%d:%02d %s", hour % 12 ? hour % 12 : 12, minutes % 60,
                           hour % 24 < 12 ? "AM" : "PM");
}

static void
draw_battery_clock(cairo_t *cr, const shell_state *state, unsigned fg)
{
    BatteryInfo info = battery_get_info(state->battery);
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    int minutes = g_date_time_get_hour(now) * 60 + g_date_time_get_minute(now);
    g_autofree char *clock = format_clock(minutes, state->clock_12h);
    int baseline = info.available ? 12 : 0;

    if (info.available) {
        char percent[8];
        g_snprintf(percent, sizeof percent, "%d%%", info.percentage);
        center_text(cr, info.charging ? 24 : 19, -12, 18, fg, percent);

        unsigned color = fg;
        if (info.charging)
            color = fg == COLOR_TEXT ? 0x83e6af : fg == LIGHT_TEXT ? 0x11663d : fg;
        else if (info.percentage <= 15)
            color = fg == COLOR_TEXT ? 0xff948c : fg == LIGHT_TEXT ? 0xaa2727 : fg;

        cairo_save(cr);
        cairo_translate(cr, info.charging ? -49 : -41, -19);
        set_color(cr, color);
        cairo_set_line_width(cr, 2);
        rounded_path(cr, 0, 0, 25, 14, 3);
        cairo_stroke(cr);
        rounded_rect(cr, 27, 4, 3, 6, 1, color);
        if (info.percentage)
            rounded_rect(cr, 3, 3, MAX(1.0, 19.0 * info.percentage / 100), 8, 0.5, color);

        if (info.charging) {
            cairo_move_to(cr, 42, -3);
            cairo_line_to(cr, 33, 8);
            cairo_line_to(cr, 39, 8);
            cairo_line_to(cr, 36, 17);
            cairo_line_to(cr, 46, 5);
            cairo_line_to(cr, 40, 5);
            cairo_close_path(cr);
            cairo_fill(cr);
        }

        cairo_restore(cr);
    }

    set_color(cr, fg);
    cairo_set_line_width(cr, 1.8);
    cairo_save(cr);
    if (state->clock_12h)
        cairo_translate(cr, -13, 0);

    rounded_path(cr, -42, baseline - 8, 17, 17, 3);
    cairo_move_to(cr, -42, baseline - 2);
    cairo_line_to(cr, -25, baseline - 2);

    for (int x = -38; x <= -29; x += 9) {
        cairo_move_to(cr, x, baseline - 11);
        cairo_line_to(cr, x, baseline - 5);
    }

    cairo_stroke(cr);
    cairo_restore(cr);
    center_text(cr, 12, baseline, state->clock_12h ? 18 : 21, fg, clock);
}

static void
draw_bell(cairo_t *cr, unsigned fg, unsigned fill, gboolean recent)
{
    set_color(cr, fg);
    cairo_set_line_width(cr, 2.6);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_move_to(cr, 0, -16);
    cairo_line_to(cr, 0, -13);
    cairo_move_to(cr, -14, 9);
    cairo_curve_to(cr, -8, 3, -13, -13, 0, -13);
    cairo_curve_to(cr, 13, -13, 8, 3, 14, 9);
    cairo_close_path(cr);
    cairo_move_to(cr, -4, 14);
    cairo_curve_to(cr, -2, 17, 2, 17, 4, 14);
    cairo_stroke(cr);

    if (recent) {
        set_color(cr, fill);
        cairo_arc(cr, 11, -11, 8, 0, 2 * G_PI);
        cairo_fill(cr);
        set_color(cr, 0xff795e);
        cairo_arc(cr, 11, -11, 5, 0, 2 * G_PI);
        cairo_fill(cr);
    }
}

static void
draw_app_icon(cairo_t *cr, const shell_state *state, shell_action action, unsigned fg, unsigned fill)
{
    set_color(cr, fg);
    cairo_set_line_width(cr, 3);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);

    switch (action) {
    case ACTION_LAUNCHER:
        for (int y = -12; y <= 12; y += 12) {
            for (int x = -12; x <= 12; x += 12) {
                cairo_arc(cr, x, y, 4.5, 0, 2 * G_PI);
                cairo_fill(cr);
            }
        }

        break;
    case ACTION_NAVIGATION:
        cairo_move_to(cr, 0, -18);
        cairo_line_to(cr, 16, 16);
        cairo_line_to(cr, 0, 9);
        cairo_line_to(cr, -16, 16);
        cairo_close_path(cr);
        cairo_fill(cr);
        break;
    case ACTION_MEDIA:
        cairo_move_to(cr, -9, 10);
        cairo_line_to(cr, -9, -11);
        cairo_line_to(cr, 13, -16);
        cairo_line_to(cr, 13, 6);
        cairo_stroke(cr);
        cairo_move_to(cr, -9, -7);
        cairo_line_to(cr, 13, -12);
        cairo_stroke(cr);
        rounded_rect(cr, -18, 6, 11, 10, 5, fg);
        rounded_rect(cr, 4, 2, 11, 10, 5, fg);
        break;
    case ACTION_TELEPHONY:
        cairo_move_to(cr, -16, -13);
        cairo_curve_to(cr, -17, -6, 4, 18, 13, 16);
        cairo_line_to(cr, 17, 10);
        cairo_line_to(cr, 8, 4);
        cairo_line_to(cr, 4, 7);
        cairo_curve_to(cr, 0, 5, -5, 0, -7, -4);
        cairo_line_to(cr, -4, -8);
        cairo_line_to(cr, -10, -17);
        cairo_close_path(cr);
        cairo_fill_preserve(cr);
        cairo_stroke(cr);
        break;
    case ACTION_WEATHER:
        weather_icon(cr, "weather-few-clouds", 0, 0, 40, fg);
        break;
    case ACTION_NOTIFICATIONS:
        draw_bell(cr, fg, fill, state->note.count > 0);
        break;
    case ACTION_CALENDAR:
        rounded_path(cr, -15, -13, 30, 29, 5);
        cairo_move_to(cr, -15, -5);
        cairo_line_to(cr, 15, -5);

        for (int x = -8; x <= 8; x += 16) {
            cairo_move_to(cr, x, -17);
            cairo_line_to(cr, x, -10);
        }

        cairo_stroke(cr);

        for (int x = -8; x <= 8; x += 8)
            rounded_rect(cr, x - 2, 3, 4, 4, 1, fg);

        break;
    case ACTION_MOTION:
        cairo_new_sub_path(cr);
        cairo_arc(cr, 0, 2, 16, G_PI * 0.75, G_PI * 2.25);
        cairo_stroke(cr);

        for (int i = -2; i <= 2; i++) {
            cairo_save(cr);
            cairo_translate(cr, 0, 2);
            cairo_rotate(cr, i * G_PI / 4);
            cairo_move_to(cr, 0, -16);
            cairo_line_to(cr, 0, -13);
            cairo_stroke(cr);
            cairo_restore(cr);
        }

        cairo_arc(cr, 0, 2, 3, 0, 2 * G_PI);
        cairo_fill(cr);
        cairo_move_to(cr, 0, 2);
        cairo_line_to(cr, 6, -7);
        cairo_stroke(cr);
        break;
    case ACTION_BATTERY:
        rounded_path(cr, -17, -10, 30, 20, 4);
        cairo_stroke(cr);
        rounded_rect(cr, 16, -5, 3, 10, 1, fg);
        rounded_rect(cr, -13, -6, 16, 12, 1, fg);
        break;
    case ACTION_SETTINGS:
        for (int i = 0; i < 8; i++) {
            rounded_rect(cr, -3, -18, 6, 9, 1.5, fg);
            cairo_rotate(cr, G_PI / 4);
        }

        cairo_arc(cr, 0, 0, 14, 0, 2 * G_PI);
        cairo_fill(cr);
        set_color(cr, fill);
        cairo_arc(cr, 0, 0, 6, 0, 2 * G_PI);
        cairo_fill(cr);
        break;
    default:
        break;
    }
}

void
draw_button(cairo_t *cr, const shell_state *state, int index)
{
    gboolean settings = state->page == PAGE_SETTINGS || state->page == PAGE_DRIVING || state->page == PAGE_ABOUT;
    if (settings && index >= FIRST_ROW) {
        draw_setting(cr, state, index);
        return;
    }

    const shell_button *b = get_button(state, index);
    shell_button shifted;
    if (state->page == PAGE_HOME && state->list_hidden && index >= FIRST_ROW) {
        shifted = *b;
        shifted.y += 248;
        b = &shifted;
    }

    unsigned fill = state->light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned accent = state->accent;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    if (b->action == ACTION_EVENTS_PREV || b->action == ACTION_EVENTS_NEXT) {
        if (state->event_count <= AGENDA_ROWS)
            return;

        if ((b->action == ACTION_EVENTS_PREV && !state->event_offset) ||
            (b->action == ACTION_EVENTS_NEXT && state->event_offset + AGENDA_ROWS >= state->event_count))
            fg = state->light ? LIGHT_DIM : COLOR_DIM;
    }

    shell_action action = button_action(state, index, b);
    gboolean tile = state->page == PAGE_DRAWER && index >= FIRST_ROW;
    gboolean selected = FALSE;
    if (index < FIRST_ROW)
        selected = (action == ACTION_LAUNCHER && state->page == PAGE_DRAWER) ||
                   (action == ACTION_NAVIGATION && (state->page == PAGE_HOME || state->page == PAGE_NAVIGATION)) ||
                   (action == ACTION_MEDIA && state->page == PAGE_MEDIA) ||
                   (action == ACTION_SETTINGS && settings) ||
                   (action == ACTION_MOTION && state->page == PAGE_MOTION) ||
                   (action == ACTION_BATTERY && state->page == PAGE_BATTERY) ||
                   (action == ACTION_TELEPHONY && state->page >= PAGE_TELEPHONY && state->page <= PAGE_RING) ||
                   (action == ACTION_WEATHER && state->page == PAGE_WEATHER) ||
                   (action == ACTION_CALENDAR && state->page == PAGE_CALENDAR) ||
                   (action == ACTION_NOTIFICATIONS && (state->page == PAGE_HOME ? !state->list_hidden : state->list_open));

    gboolean control = b->action >= ACTION_PREVIOUS && b->action <= ACTION_NEXT;
    gboolean primary = selected || b->action == ACTION_PLAY ||
                       (action == ACTION_CONTACTS && !state->recents) ||
                       (action == ACTION_RECENTS && state->recents);
    int radius = tile ? 54 : action == ACTION_LAUNCHER ? 20 : b->h / 2;
    if (tile) {
        static const unsigned colors[] = {
            0x2669cc, 0xac427e, 0x11805e, 0x356797,
            0x007b83, 0x6955ba, 0xb44c34, 0x157477, 0x495d74
        };

        fill = colors[index - FIRST_ROW];
        fg = 0xffffff;
    }

    if (primary || index == state->pressed) {
        fill = accent;
        fg = state->light ? LIGHT_CARD : COLOR_BG;
    }

    if (!call_enabled(state, b)) {
        fg = state->light ? LIGHT_DIM : COLOR_DIM;
    } else if (b->action == ACTION_DIAL || b->action == ACTION_ANSWER ||
               b->action == ACTION_HANGUP) {
        fill = b->action == ACTION_HANGUP ? 0xb83342 : 0x10754b;
        fg = 0xffffff;
    }

    if (index == state->pressed)
        fill = state->light ? 0x28445d : 0xe0f6ff;

    if (index == state->focus && !selected)
        rounded_rect(cr, b->x - 4, b->y - 4, b->w + 8, b->h + 8, radius + 4,
                     primary ? (state->light ? LIGHT_TEXT : COLOR_TEXT) : accent);

    rounded_rect(cr, b->x, b->y, b->w, b->h, radius, fill);
    cairo_save(cr);
    cairo_translate(cr, b->x + b->w / 2, b->y + b->h / 2);
    set_color(cr, fg);

    if (tile || (index >= 0 && index <= (int)G_N_ELEMENTS(state->recent))) {
        if (tile)
            cairo_scale(cr, 2.6, 2.6);
        draw_app_icon(cr, state, action, fg, fill);
    } else if (b->action == ACTION_CALENDAR) {
        draw_battery_clock(cr, state, fg);
    } else if (b->action >= ACTION_MONTH_PREV && b->action <= ACTION_DAY_NEXT) {
        gboolean prev = b->action == ACTION_MONTH_PREV || b->action == ACTION_DAY_PREV;
        transport(cr, prev ? ACTION_PREVIOUS : ACTION_NEXT, FALSE);
    } else if (b->action == ACTION_NOTIFICATIONS) {
        draw_bell(cr, fg, fill, state->note.count > 0);
    } else if (b->action == ACTION_WEATHER) {
        const WeatherInfo *w = weather_get_info(state->weather);
        if (*w->temperature) {
            weather_icon(cr, w->icon, -35, 0, 32, fg);
            center_text(cr, 15, 0, 18, fg, w->temperature);
        } else {
            draw_app_icon(cr, state, ACTION_WEATHER, fg, fill);
        }
    } else if (control) {
        transport(cr, b->action, state->info.playing);
    } else {
        center_text(cr, 0, 0, 22, fg, b->label);
    }

    cairo_restore(cr);
}

void
draw_banner(cairo_t *cr, const shell_state *state, const NotificationItem *note)
{
    unsigned card = state->light ? LIGHT_CARD : COLOR_CARD;
    unsigned accent = state->accent;
    unsigned fg = state->light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = state->light ? LIGHT_DIM : COLOR_DIM;

    cairo_save(cr);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.23);
    rounded_path(cr, 48, 45, 680, 142, 28);
    cairo_fill(cr);
    rounded_rect(cr, 48, 38, 680, 142, 28, card);
    rounded_rect(cr, 66, 62, 6, 94, 3, accent);
    cairo_rectangle(cr, 86, 40, 615, 138);
    cairo_clip(cr);
    notification_label(cr, 90, 76, 611, 19, accent, *note->app ? note->app : "Notification", TRUE);
    notification_label(cr, 90, 118, 611, 27, fg, state->hidden ? "New notification" : note->title, TRUE);
    notification_label(cr, 90, 154, 611, 22, dim, state->hidden ? "Message hidden" : note->body, FALSE);
    cairo_restore(cr);
}
