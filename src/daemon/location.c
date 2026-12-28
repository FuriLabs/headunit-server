/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "daemon/location.h"

#include <geoclue.h>
#include <math.h>

#define DESKTOP_ID "io.furios.HeadunitServer"
#define GEOCLUE_BUS_NAME "org.freedesktop.GeoClue2"
#define GEOCLUE_MANAGER_PATH "/org/freedesktop/GeoClue2/Manager"
#define FIX_TIMEOUT (10 * G_TIME_SPAN_SECOND)
#define RETRY_INTERVAL (5 * G_TIME_SPAN_SECOND)

struct location {
    GClueManager *manager;
    GClueClient *client;
    char *client_path;
    char *fix_path;
    GCancellable *cancel;
    GClueAccuracyLevel accuracy;
    LocationInfo info;
    gint64 expires;
    gint64 retry_at;
    LocationCallback callback;
    gpointer data;
};

static void
location_changed(Location *state, GClueLocation *fix)
{
    double latitude = gclue_location_get_latitude(fix);
    double longitude = gclue_location_get_longitude(fix);
    if (!isfinite(latitude) || !isfinite(longitude) ||
        fabs(latitude) > 90 || fabs(longitude) > 180)
        return;

    state->info = (LocationInfo) {
        .status = LOCATION_WAITING,
        .speed = -1,
        .heading = -1,
        .speed_mps = -1,
        .bearing = -1
    };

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
    state->info.latitude = latitude;
    state->info.longitude = longitude;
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
client_deleted(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)data;

    g_autoptr(GError) error = NULL;
    if (!gclue_manager_call_delete_client_finish(GCLUE_MANAGER(source), result, &error))
        g_debug("Failed to delete location client: %s", error->message);
}

static void
client_release(Location *state)
{
    if (state->client)
        g_signal_handlers_disconnect_by_data(state->client, state);

    if (state->manager && state->client_path)
        gclue_manager_call_delete_client(state->manager, state->client_path, NULL,
                                         client_deleted, NULL);

    g_clear_object(&state->client);
    g_clear_object(&state->manager);
    g_clear_pointer(&state->client_path, g_free);
    g_clear_pointer(&state->fix_path, g_free);
}

static void
location_failed(Location *state, const GError *error)
{
    if (!state->cancel)
        return;

    if (state->info.status == LOCATION_READY)
        state->expires = 0;
    else
        state->info.status = LOCATION_UNAVAILABLE;

    g_debug("Location unavailable: %s", error ? error->message : "Unknown error");
    client_release(state);
    state->retry_at = g_get_monotonic_time() + RETRY_INTERVAL;
}

static void
fix_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;

    Location *state = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GClueLocation) fix = gclue_location_proxy_new_finish(result, &error);

    if (state->cancel && state->client) {
        /* Ignore a location proxy that completed after a newer fix arrived. */
        if (fix && g_strcmp0(g_dbus_proxy_get_object_path(G_DBUS_PROXY(fix)), state->fix_path) == 0) {
            location_changed(state, fix);
        } else if (error) {
            g_debug("Failed to read location: %s", error->message);
        }
    }

    g_atomic_rc_box_release(state);
}

static void
request_fix(Location *state, const char *path)
{
    if (!state->cancel || !path || g_str_equal(path, "/") ||
        g_strcmp0(state->fix_path, path) == 0)
        return;

    g_free(state->fix_path);
    state->fix_path = g_strdup(path);
    gclue_location_proxy_new(g_dbus_proxy_get_connection(G_DBUS_PROXY(state->client)),
                             G_DBUS_PROXY_FLAGS_NONE,
                             GEOCLUE_BUS_NAME,
                             path,
                             state->cancel,
                             fix_ready,
                             g_atomic_rc_box_acquire(state));
}

static void
location_updated(GClueClient *client, const char *old_path, const char *new_path, gpointer data)
{
    (void)client;
    (void)old_path;

    request_fix(data, new_path);
}

static void
client_started(GObject *source, GAsyncResult *result, gpointer data)
{
    Location *state = data;
    g_autoptr(GError) error = NULL;
    GClueClient *client = GCLUE_CLIENT(source);

    if (!gclue_client_call_start_finish(client, result, &error))
        location_failed(state, error);
    else if (state->cancel && state->client && !state->fix_path)
        request_fix(state, gclue_client_get_location(client));

    g_atomic_rc_box_release(state);
}

static void
client_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;

    Location *state = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GClueClient) client = gclue_client_proxy_new_finish(result, &error);

    if (state->cancel && client) {
        state->client = g_steal_pointer(&client);
        gclue_client_set_desktop_id(state->client, DESKTOP_ID);
        gclue_client_set_requested_accuracy_level(state->client, state->accuracy);
        g_signal_connect(state->client, "location-updated", G_CALLBACK(location_updated), state);
        gclue_client_call_start(state->client, state->cancel, client_started,
                                g_atomic_rc_box_acquire(state));
    } else {
        location_failed(state, error);
    }

    g_atomic_rc_box_release(state);
}

static void
client_created(GObject *source, GAsyncResult *result, gpointer data)
{
    Location *state = data;
    GClueManager *manager = GCLUE_MANAGER(source);
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;

    if (!gclue_manager_call_create_client_finish(manager, &path, result, &error)) {
        location_failed(state, error);
    } else if (!state->cancel) {
        gclue_manager_call_delete_client(manager, path, NULL, client_deleted, NULL);
    } else {
        state->client_path = g_steal_pointer(&path);
        gclue_client_proxy_new(g_dbus_proxy_get_connection(G_DBUS_PROXY(manager)),
                               G_DBUS_PROXY_FLAGS_NONE,
                               GEOCLUE_BUS_NAME,
                               state->client_path,
                               state->cancel,
                               client_ready,
                               g_atomic_rc_box_acquire(state));
    }

    g_atomic_rc_box_release(state);
}

static void
manager_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;

    Location *state = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GClueManager) manager = gclue_manager_proxy_new_for_bus_finish(result, &error);

    if (state->cancel && manager) {
        state->manager = g_steal_pointer(&manager);
        gclue_manager_call_create_client(state->manager, NULL, client_created,
                                         g_atomic_rc_box_acquire(state));
    } else {
        location_failed(state, error);
    }

    g_atomic_rc_box_release(state);
}

static void
start_client(Location *state)
{
    state->retry_at = 0;
    gclue_manager_proxy_new_for_bus(G_BUS_TYPE_SYSTEM,
                                    G_DBUS_PROXY_FLAGS_NONE,
                                    GEOCLUE_BUS_NAME,
                                    GEOCLUE_MANAGER_PATH,
                                    state->cancel,
                                    manager_ready,
                                    g_atomic_rc_box_acquire(state));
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
    state->accuracy = accuracy == LOCATION_EXACT ? GCLUE_ACCURACY_LEVEL_EXACT : GCLUE_ACCURACY_LEVEL_CITY;
    start_client(state);
    return state;
}

LocationInfo
location_read(Location *state)
{
    gint64 now = g_get_monotonic_time();
    if (state->retry_at && now >= state->retry_at)
        start_client(state);

    LocationInfo info = state->info;
    if (info.status == LOCATION_READY && now >= state->expires) {
        /* Keep the position and its real timestamp */
        info.status = LOCATION_STALE;
        info.speed = -1;
        info.heading = -1;
        info.speed_mps = -1;
        info.bearing = -1;
    }

    return info;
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
    client_release(state);
    g_atomic_rc_box_release(state);
}
