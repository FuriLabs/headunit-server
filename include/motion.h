/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef MOTION_H
#define MOTION_H

#include <cairo.h>
#include <glib.h>

typedef struct motion_sensor MotionSensor;

typedef enum {
    MOTION_WAITING,
    MOTION_READY,
    MOTION_UNAVAILABLE,
    MOTION_STALE
} MotionStatus;

typedef struct {
    MotionStatus status;
    int speed;
    int heading;
} MotionInfo;

/**
 * Request location updates for the Motion applet.
 *
 * @return Motion sensor client
 */
MotionSensor *
motion_sensor_new(void);

/**
 * Read the latest speed and compass heading.
 *
 * @param sensor Motion sensor client
 * @return Speed in km/h and heading in degrees, with -1 for missing readings
 */
MotionInfo
motion_sensor_read(MotionSensor *sensor);

/**
 * Stop location updates and release the client.
 *
 * @param sensor Motion sensor client or NULL
 */
void
motion_sensor_free(MotionSensor *sensor);

/**
 * Draw the compass and speedometer.
 *
 * @param cr Drawing context
 * @param info Current motion readings
 * @param light Use the light theme
 * @param accent Shell accent color
 */
void
draw_motion(cairo_t *cr, const MotionInfo *info, gboolean light, unsigned accent);

#endif
