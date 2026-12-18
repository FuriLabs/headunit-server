/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "location.h"

#include <geoclue.h>

#define DESKTOP_ID "io.furios.HeadunitServer"
#define FIX_TIMEOUT (10 * G_TIME_SPAN_SECOND)

struct location {
    GClueSimple *client;
    GCancellable *cancel;
    LocationInfo info;
    gint64 expires;
    LocationCallback callback;
    gpointer data;
};

static void
location_changed(GClueSimple *client, GParamSpec *pspec, gpointer data)
{
    (void)pspec;

    Location *state = data;
    GClueLocation *fix = gclue_simple_get_location(client);

    state->info = (LocationInfo) {
        .status = LOCATION_WAITING,
        .speed = -1,
        .heading = -1,
        .speed_mps = -1,
        .bearing = -1
    };

    if (!fix)
        return;

    gint64 now = g_get_real_time();
    gint64 age = 0;
    GVariant *stamp = gclue_location_get_timestamp(fix);
    if (stamp && g_variant_is_of_type(stamp, G_VARIANT_TYPE("(tt)"))) {
        guint64 seconds, usec;
        g_variant_get(stamp, "(tt)", &seconds, &usec);
        if (seconds && seconds < G_MAXINT64 / G_TIME_SPAN_SECOND && usec < G_TIME_SPAN_SECOND)
            age = now - (gint64)seconds * G_TIME_SPAN_SECOND - (gint64)usec;
    }

    state->expires = g_get_monotonic_time() + FIX_TIMEOUT - CLAMP(age, 0, FIX_TIMEOUT);
    double speed = gclue_location_get_speed(fix);
    double heading = gclue_location_get_heading(fix);
    state->info.status = LOCATION_READY;
    state->info.latitude = gclue_location_get_latitude(fix);
    state->info.longitude = gclue_location_get_longitude(fix);
    state->info.accuracy = gclue_location_get_accuracy(fix);
    state->info.timestamp = (now - age) / (double)G_TIME_SPAN_SECOND;
    state->info.speed_mps = speed >= 0 ? speed : -1;
    state->info.bearing = heading >= 0 && heading <= 360 ? heading : -1;
    if (speed >= 0 && speed < G_MAXINT / 3.6)
        state->info.speed = (int)(speed * 3.6 + 0.5);
    if (heading >= 0 && heading <= 360)
        state->info.heading = (int)(heading + 0.5) % 360;

    if (state->callback)
        state->callback(&state->info, state->data);
}

static void
geoclue_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;

    Location *state = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GClueSimple) client = gclue_simple_new_finish(result, &error);
    if (state->cancel && client) {
        state->client = g_steal_pointer(&client);
        g_signal_connect(state->client, "notify::location", G_CALLBACK(location_changed), state);
        location_changed(state->client, NULL, state);
    } else if (state->cancel) {
        state->info.status = LOCATION_UNAVAILABLE;
        g_debug("Location unavailable: %s", error ? error->message : "Unknown error");
    }

    g_atomic_rc_box_release(state);
}

Location *
location_new(LocationAccuracy accuracy, LocationCallback callback, gpointer data)
{
    Location *state = g_atomic_rc_box_new0(Location);
    state->info = (LocationInfo) {
        .status = LOCATION_WAITING,
        .speed = -1,
        .heading = -1,
        .speed_mps = -1,
        .bearing = -1
    };
    state->callback = callback;
    state->data = data;
    state->cancel = g_cancellable_new();
    gclue_simple_new(DESKTOP_ID,
                     accuracy == LOCATION_EXACT ? GCLUE_ACCURACY_LEVEL_EXACT : GCLUE_ACCURACY_LEVEL_CITY,
                     state->cancel,
                     geoclue_ready,
                     g_atomic_rc_box_acquire(state));
    return state;
}

LocationInfo
location_read(Location *state)
{
    if (state->info.status == LOCATION_READY && g_get_monotonic_time() >= state->expires)
        return (LocationInfo) {
            .status = LOCATION_STALE,
            .speed = -1,
            .heading = -1,
            .speed_mps = -1,
            .bearing = -1
        };

    return state->info;
}

void
location_free(Location *state)
{
    if (!state)
        return;

    state->callback = NULL;
    state->data = NULL;
    g_cancellable_cancel(state->cancel);
    g_clear_object(&state->cancel);
    if (state->client)
        g_signal_handlers_disconnect_by_data(state->client, state);

    g_clear_object(&state->client);
    g_atomic_rc_box_release(state);
}
