/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef LOCATION_H
#define LOCATION_H

#include <glib.h>

typedef struct location Location;

typedef enum {
    LOCATION_CITY,
    LOCATION_EXACT
} LocationAccuracy;

typedef enum {
    LOCATION_WAITING,
    LOCATION_READY,
    LOCATION_UNAVAILABLE,
    LOCATION_STALE
} LocationStatus;

typedef struct {
    LocationStatus status;
    int speed;          /* Rounded km/h */
    int heading;        /* Rounded degrees */
    double latitude;
    double longitude;
    double timestamp;   /* Unix seconds */
    double accuracy;    /* Metres */
    double speed_mps;   /* Metres per second */
    double bearing;     /* Degrees */
} LocationInfo;

typedef void (*LocationCallback)(const LocationInfo *info, gpointer data);

/**
 * Start receiving location updates.
 *
 * @param accuracy City-level or exact location
 * @param callback Optional listener for incoming fixes
 * @param data Listener data
 * @return Location client
 */
Location *
location_new(LocationAccuracy accuracy, LocationCallback callback, gpointer data);

/**
 * Read the latest fix.
 *
 * @param location Location client
 * @return Location, speed and bearing (-1 for unavailable speed or heading)
 */
LocationInfo
location_read(Location *location);

/**
 * Stop location updates and release the client.
 *
 * @param location Location client or NULL
 */
void
location_free(Location *location);

#endif
