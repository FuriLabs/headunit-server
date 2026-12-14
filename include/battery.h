/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef BATTERY_H
#define BATTERY_H

#include <glib.h>

typedef struct battery Battery;

typedef struct {
    gboolean available;
    gboolean charging;
    int percentage;
} BatteryInfo;

/**
 * Monitor the UPower display device.
 *
 * @return Battery instance
 */
Battery *
battery_new(void);

/**
 * Read the latest battery status.
 *
 * @param battery Battery instance
 * @return Cached battery status
 */
BatteryInfo
battery_get_info(Battery *battery);

/**
 * Stop monitoring the battery and release the instance.
 *
 * @param battery Battery instance
 */
void
battery_free(Battery *battery);

#endif
