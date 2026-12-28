/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef MAP_H
#define MAP_H

#include "daemon/location.h"
#include "applet/shell.h"

typedef struct map Map;

/**
 * Allocate a map applet.
 *
 * @return Map applet
 */
Map *
map_new(void);

/**
 * Queue an input event.
 *
 * @param map Map applet
 * @param action Touch phase
 * @param x Horizontal coordinate relative to the map
 * @param y Vertical coordinate relative to the map
 * @param width Visible map width
 */
void
map_touch(Map *map, headunit_touch_action action, int x, int y, int width);

/**
 * Check whether guidance requires location in the background.
 *
 * @param map Map applet
 * @return TRUE during navigation
 */
gboolean
map_navigating(const Map *map);

/**
 * Apply pending input.
 *
 * @param map Map applet
 * @param info Current location readings
 * @param visible Whether the map is on screen
 * @param light Use daytime colors
 * @param clock_12h Use the desktop 12-hour clock for arrival times
 * @return Revision used for Cairo damage tracking
 */
guint64
map_update(Map *map, const LocationInfo *info, gboolean visible, gboolean light, gboolean clock_12h);

/**
 * Paint the visible portion of the map and its controls.
 *
 * @param cr Drawing context
 * @param map Map applet
 * @param light Use daytime colors
 * @param accent Shell accent
 * @param x Left edge
 * @param y Top edge
 * @param width Visible width
 * @param height Visible height
 */
void
draw_map(cairo_t *cr, const Map *map, gboolean light, unsigned accent,
         int x, int y, int width, int height);

/**
 * Release navigation and graphics resources on disconnect.
 *
 * @param map Map applet
 */
void
map_suspend(Map *map);

/**
 * Destroy the map and its input queue.
 *
 * @param map Map applet
 */
void
map_free(Map *map);

/**
 * Apply a two-finger zoom gesture to the active map.
 *
 * @param map Active map
 * @param scale Relative distance between the fingers
 */
void
map_pinch(Map *map, double scale);

#endif
