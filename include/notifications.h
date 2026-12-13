/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef NOTIFICATIONS_H
#define NOTIFICATIONS_H

#include <glib.h>

typedef struct notifications Notifications;

#define NOTIFICATION_LIMIT 3

typedef struct {
    char app[128];
    char title[256];
    char body[512];
} NotificationItem;

typedef struct {
    NotificationItem items[NOTIFICATION_LIMIT];
    guint count;
    guint highlight;
    gboolean banner;
    NotificationItem current;
} NotificationInfo;

/**
 * Start observing notifications.
 *
 * @return Observer
 */
Notifications *
notifications_new(void);

/**
 * Copy recent notifications and advance the banner queue.
 *
 * @param notifications Observer
 * @param[out] info Caller-owned snapshot
 */
void
notifications_snapshot(Notifications *notifications, NotificationInfo *info);

/**
 * Close the private monitor connection.
 *
 * @param notifications Observer
 */
void
notifications_free(Notifications *notifications);

#endif
