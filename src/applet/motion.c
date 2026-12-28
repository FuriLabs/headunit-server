/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "applet/motion.h"
#include "applet/widgets.h"

#include <math.h>

static void
tick(cairo_t *cr, double angle, int length, int width, unsigned color)
{
    cairo_save(cr);
    cairo_rotate(cr, angle);
    set_color(cr, color);
    cairo_set_line_width(cr, width);
    cairo_move_to(cr, 0, -179);
    cairo_line_to(cr, 0, -179 + length);
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void
draw_compass(cairo_t *cr, int heading, unsigned fg, unsigned dim, unsigned accent, unsigned track)
{
    static const char *points[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    cairo_save(cr);
    cairo_translate(cr, 328, 309);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);

    set_color(cr, track);
    cairo_set_line_width(cr, 5);
    cairo_new_sub_path(cr);
    cairo_arc(cr, 0, 0, 194, 0, 2 * G_PI);
    cairo_stroke(cr);

    for (int i = 0; i < 72; i++) {
        gboolean major = i % 9 == 0;
        tick(cr, i * G_PI / 36, major ? 15 : 6, major ? 4 : 2, major ? accent : dim);
    }

    for (int i = 0; i < 8; i++) {
        double angle = i * G_PI / 4;
        center_text(cr, 134 * sin(angle), -134 * cos(angle), i % 2 ? 19 : 26,
                    i == 0 ? accent : i % 2 ? dim : fg, points[i]);
    }

    if (heading >= 0) {
        cairo_rotate(cr, heading * G_PI / 180);
        for (int i = 0; i < 2; i++) {
            set_color(cr, i ? dim : accent);
            cairo_move_to(cr, 0, -103);
            cairo_line_to(cr, 26, 0);
            cairo_line_to(cr, -26, 0);
            cairo_close_path(cr);
            cairo_fill(cr);
            cairo_rotate(cr, G_PI);
        }
    }

    set_color(cr, track);
    cairo_arc(cr, 0, 0, 13, 0, 2 * G_PI);
    cairo_fill(cr);
    cairo_restore(cr);

    if (heading >= 0) {
        char label[32];
        g_snprintf(label, sizeof label, "%d°  %s", heading, points[((heading + 22) / 45) % 8]);
        center_text(cr, 328, 561, 37, fg, label);
    }
}

static void
draw_speed(cairo_t *cr, int speed, unsigned fg, unsigned dim, unsigned accent, unsigned track)
{
    double start = -3 * G_PI / 4;
    double sweep = 3 * G_PI / 2;
    cairo_save(cr);
    cairo_translate(cr, 952, 327);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 17);
    set_color(cr, track);
    cairo_new_sub_path(cr);
    cairo_arc(cr, 0, 0, 206, start - G_PI_2, start + sweep - G_PI_2);
    cairo_stroke(cr);

    if (speed > 0) {
        set_color(cr, accent);
        cairo_arc(cr, 0, 0, 206, start - G_PI_2, start + sweep * MIN(speed, 240) / 240 - G_PI_2);
        cairo_stroke(cr);
    }

    for (int i = 0; i <= 48; i++) {
        double angle = start + sweep * i / 48;
        gboolean major = i % 8 == 0;
        tick(cr, angle, major ? 16 : 7, major ? 4 : 2, i * 5 <= speed ? accent : dim);
        if (major) {
            char label[8];
            g_snprintf(label, sizeof label, "%d", i * 5);
            center_text(cr, 137 * sin(angle), -137 * cos(angle), 21, dim, label);
        }
    }

    char value[16] = "-";
    if (speed >= 0)
        g_snprintf(value, sizeof value, "%d", speed);

    center_text(cr, 0, 0, 106, fg, value);
    center_text(cr, 0, 87, 30, accent, "km/h");
    cairo_restore(cr);
}

void
draw_motion(cairo_t *cr, const LocationInfo *info, gboolean light, unsigned accent)
{
    unsigned card = light ? LIGHT_CARD : COLOR_CARD;
    unsigned track = light ? LIGHT_BUTTON : COLOR_BUTTON;
    unsigned fg = light ? LIGHT_TEXT : COLOR_TEXT;
    unsigned dim = light ? LIGHT_DIM : COLOR_DIM;
    const char *status = NULL;
    if (info->status == LOCATION_WAITING)
        status = "Waiting for location...";
    else if (info->status == LOCATION_UNAVAILABLE)
        status = "Location unavailable";
    else if (info->status == LOCATION_STALE)
        status = "Waiting for a new fix...";

    rounded_rect(cr, 16, 16, 1248, 608, 32, card);
    rounded_rect(cr, 639, 68, 2, 498, 1, track);
    center_text(cr, 328, 69, 30, fg, "Compass");
    center_text(cr, 952, 69, 30, fg, "Speed");
    draw_compass(cr, info->heading, fg, dim, accent, track);
    draw_speed(cr, info->speed, fg, dim, accent, track);
    if (info->heading < 0)
        center_text(cr, 328, 561, 23, dim, status ? status : "Heading unavailable");
    if (info->speed < 0)
        center_text(cr, 952, 561, 23, dim, status ? status : "Speed unavailable");
}
