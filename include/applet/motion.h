/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef MOTION_H
#define MOTION_H

#include "daemon/location.h"

#include <cairo.h>

/**
 * Draw the compass and speedometer.
 *
 * @param cr Drawing context
 * @param info Current motion readings
 * @param light Use the light theme
 * @param accent Shell accent color
 */
void
draw_motion(cairo_t *cr, const LocationInfo *info, gboolean light, unsigned accent);

#endif
