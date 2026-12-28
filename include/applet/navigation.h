/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef NAVIGATION_H
#define NAVIGATION_H

#include <cairo.h>
#include <glib.h>
#include <organicmaps.h>

#define TURN_ROWS 4
#define MAX_LANES 12

#define NAV_BANNER_X 20
#define NAV_BANNER_Y 20
#define NAV_BANNER_WIDTH 434
#define NAV_BANNER_HEIGHT 86
#define NAV_LANES_Y 116
#define NAV_LANES_HEIGHT 58

typedef struct {
    OrganicMapsGuidance guide;
    OrganicMapsLane lanes[MAX_LANES];
    OrganicMapsManoeuvre turns[TURN_ROWS];
    double distances[TURN_ROWS];
    size_t count;
    size_t first;
    size_t offset;
    size_t rows;
    gboolean open;
    gboolean rebuilding;
} Navigation;

/**
 * Refresh guidance and the visible part of the turn list.
 *
 * @param nav Navigation state
 * @param engine Active map engine
 * @param changed Whether the route geometry changed
 */
void
navigation_update(Navigation *nav, OrganicMapsEngine *engine, gboolean changed);

/**
 * Handle a tap in the turn list.
 *
 * @param nav Navigation state
 * @param engine Active map engine
 * @param x Horizontal position relative to the list
 * @param y Vertical position in the map
 */
void
navigation_tap(Navigation *nav, OrganicMapsEngine *engine, int x, int y);

/**
 * Format a distance using the current map measurement units.
 *
 * @param out Destination buffer
 * @param size Destination buffer size
 * @param meters Distance in metres
 * @param units Map measurement units
 */
void
navigation_distance(char *out, size_t size, double meters, OrganicMapsUnits units);

/**
 * Check whether a point hits the compact turn banner.
 *
 * @param x Horizontal coordinate relative to the map
 * @param y Vertical coordinate relative to the map
 * @return TRUE if the point hits the turn banner
 */
gboolean
navigation_banner_hit(int x, int y);

/**
 * Check whether a point hits the optional lane guide.
 *
 * @param nav Navigation state
 * @param x Horizontal coordinate relative to the map
 * @param y Vertical coordinate relative to the map
 * @return TRUE if the point hits the lane guide
 */
gboolean
navigation_lanes_hit(const Navigation *nav, int x, int y);

/**
 * Determine the top edge of the speed camera warning.
 *
 * @param nav Navigation state
 * @return Vertical coordinate below the turn and lane panels
 */
int
navigation_warning_y(const Navigation *nav);

/**
 * Paint turn directions and lane recommendations or the expanded turn list.
 *
 * @param cr Drawing context
 * @param nav Navigation state
 * @param units Map measurement units
 * @param width Visible map width
 * @param card Surface color
 * @param bg Secondary surface color
 * @param fg Text color
 * @param accent Highlight color
 */
void
navigation_draw(cairo_t *cr, const Navigation *nav, OrganicMapsUnits units, int width, unsigned card,
                unsigned bg, unsigned fg, unsigned accent);

#endif
