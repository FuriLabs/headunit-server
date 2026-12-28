/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "daemon/overdrive.h"

#define POWER_PROFILES_NAME "org.freedesktop.UPower.PowerProfiles"
#define POWER_PROFILES_PATH "/org/freedesktop/UPower/PowerProfiles"
#define POWER_PROFILES_TIMEOUT 3000

static void
on_overdrive_enabled(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)data;

    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    if (!reply)
        g_warning("Failed to enable overdrive: %s", error->message);
}

GDBusConnection *
overdrive_enable(GCancellable *cancellable)
{
    g_autoptr(GError) error = NULL;

    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, cancellable, &error);
    if (!bus) {
        g_warning("Failed to connect to system bus for overdrive: %s", error->message);
        return NULL;
    }

    g_dbus_connection_call(bus,
                           POWER_PROFILES_NAME,
                           POWER_PROFILES_PATH,
                           POWER_PROFILES_NAME,
                           "EnableOverdrive",
                           g_variant_new("(b)", TRUE),
                           NULL,
                           G_DBUS_CALL_FLAGS_NONE,
                           POWER_PROFILES_TIMEOUT,
                           NULL,
                           on_overdrive_enabled,
                           NULL);
    return bus;
}

void
overdrive_disable(GDBusConnection *bus)
{
    if (!bus)
        return;

    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(bus,
                                                            POWER_PROFILES_NAME,
                                                            POWER_PROFILES_PATH,
                                                            POWER_PROFILES_NAME,
                                                            "EnableOverdrive",
                                                            g_variant_new("(b)", FALSE),
                                                            NULL,
                                                            G_DBUS_CALL_FLAGS_NONE,
                                                            POWER_PROFILES_TIMEOUT,
                                                            NULL,
                                                            &error);

    if (!reply)
        g_warning("Failed to disable overdrive: %s", error->message);

    g_object_unref(bus);
}
