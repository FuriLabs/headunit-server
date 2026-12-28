/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef NOTIFICATIONS_H
#define NOTIFICATIONS_H

#include <glib.h>

typedef struct notifications Notifications;

#define NOTIFICATION_LIMIT 3
#define NOTIFICATION_TEXT_LIMIT 40

typedef struct {
    guint64 serial;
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
 * Copy recent notifications.
 *
 * @param notifications Observer
 * @param[out] info Caller-owned snapshot
 */
void
notifications_snapshot(Notifications *notifications, NotificationInfo *info);

/**
 * Dismiss a notification.
 *
 * @param notifications Observer
 * @param serial Notification serial
 * @param older Also dismiss all older notifications
 */
void
notifications_dismiss(Notifications *notifications, guint64 serial, gboolean older);

/**
 * Close the private monitor connection.
 *
 * @param notifications Observer
 */
void
notifications_free(Notifications *notifications);

#endif
