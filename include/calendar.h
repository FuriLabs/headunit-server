/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef CALENDAR_H
#define CALENDAR_H

#include <glib.h>

typedef struct calendar Calendar;

typedef struct {
    char *title;
    char *location;
    char *source;
    int start_minute;
    int end_minute;
    gint64 start;
    gboolean all_day;
    guint color;
} CalendarEvent;

typedef struct {
    GPtrArray *days[31];
    char status[96];
} CalendarMonth;

/**
 * Create a calendar client.
 *
 * @return Calendar instance
 */
Calendar *
calendar_new(void);

/**
 * Load the selected month asynchronously and refresh cached events.
 *
 * @param calendar Calendar instance
 * @param date Selected local date
 * @return Borrowed month data valid until the next update, or NULL while loading
 */
const CalendarMonth *
calendar_update(Calendar *calendar, const GDate *date);

/**
 * Cancel pending reads and release the calendar client.
 *
 * @param calendar Calendar instance
 */
void
calendar_free(Calendar *calendar);

#endif
