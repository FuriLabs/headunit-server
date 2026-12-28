/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef WIDGETS_H
#define WIDGETS_H

#include "applet/shell-private.h"

/**
 * Format a local time using the desktop clock preference.
 *
 * @param minutes Minutes since midnight.
 * @param clock_12h Whether to use a 12-hour clock
 * @return Newly allocated time label
 */
char *
format_clock(int minutes, gboolean clock_12h);

/**
 * Select an RGB drawing color.
 *
 * @param cr Cairo context
 * @param color RGB color
 */
void
set_color(cairo_t *cr, unsigned color);

/**
 * Append a rounded rectangle to the current path.
 *
 * @param cr Cairo context
 * @param x Horizontal position
 * @param y Vertical position
 * @param w Width in pixels
 * @param h Height in pixels
 * @param r Corner radius
 */
void
rounded_path(cairo_t *cr, double x, double y, double w, double h, double r);

/**
 * Fill a rounded rectangle.
 *
 * @param cr Cairo context
 * @param x Horizontal position
 * @param y Vertical position
 * @param w Width in pixels
 * @param h Height in pixels
 * @param r Corner radius
 * @param color RGB color
 */
void
rounded_rect(cairo_t *cr, double x, double y, double w, double h,
             double r, unsigned color);

/**
 * Draw text at a baseline position.
 *
 * @param cr Cairo context
 * @param x Horizontal position
 * @param y Vertical position
 * @param size Size in pixels
 * @param color RGB color
 * @param label Text to display
 * @param bold Use bold text
 */
void
text(cairo_t *cr, double x, double y, double size, unsigned color,
     const char *label, gboolean bold);

/**
 * Draw a single notification line.
 *
 * @param cr Cairo context
 * @param x Horizontal position
 * @param y Vertical baseline
 * @param width Available width in pixels
 * @param size Size in pixels
 * @param color RGB color
 * @param label Plain text
 * @param bold Use bold text
 */
void
notification_label(cairo_t *cr, double x, double y, int width, double size,
                   unsigned color, const char *label, gboolean bold);

/**
 * Draw text centered on a point.
 *
 * @param cr Cairo context
 * @param x Horizontal position
 * @param y Vertical position
 * @param size Size in pixels
 * @param color RGB color
 * @param label Text to display
 */
void
center_text(cairo_t *cr, double x, double y, double size, unsigned color,
            const char *label);

/**
 * Draw a weather condition symbol.
 *
 * @param cr Cairo context
 * @param icon Weather icon name
 * @param x Horizontal position
 * @param y Vertical position
 * @param size Size in pixels
 * @param color RGB color
 */
void
weather_icon(cairo_t *cr, const char *icon, double x, double y, double size, unsigned color);

/**
 * Draw a dock or page button.
 *
 * @param cr Cairo context
 * @param state Shell snapshot
 * @param index Button index
 */
void
draw_button(cairo_t *cr, const shell_state *state, int index);

/**
 * Draw a notification banner.
 *
 * @param cr Cairo context
 * @param state Shell snapshot
 * @param note Notification to display
 */
void
draw_banner(cairo_t *cr, const shell_state *state, const NotificationItem *note);

#endif
