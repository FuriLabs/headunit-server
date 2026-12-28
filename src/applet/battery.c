/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "applet/battery.h"

#include <gio/gio.h>
#include <math.h>

#define UPOWER_STATE_CHARGING 1

struct battery {
    GDBusProxy *proxy;
    GCancellable *cancel;
    BatteryInfo info;
};

static void
update_battery(Battery *battery)
{
    GDBusProxy *proxy = battery->proxy;
    g_autoptr(GVariant) present = g_dbus_proxy_get_cached_property(proxy, "IsPresent");
    g_autoptr(GVariant) percentage = g_dbus_proxy_get_cached_property(proxy, "Percentage");
    g_autoptr(GVariant) state = g_dbus_proxy_get_cached_property(proxy, "State");

    battery->info = (BatteryInfo){ 0 };
    if (!present || !g_variant_is_of_type(present, G_VARIANT_TYPE_BOOLEAN) ||
        !g_variant_get_boolean(present) || !percentage ||
        !g_variant_is_of_type(percentage, G_VARIANT_TYPE_DOUBLE))
        return;

    double value = g_variant_get_double(percentage);
    if (!isfinite(value) || value < 0 || value > 100)
        return;

    battery->info.available = TRUE;
    battery->info.percentage = (int)(value + 0.5);
    battery->info.charging = state && g_variant_is_of_type(state, G_VARIANT_TYPE_UINT32) &&
                             g_variant_get_uint32(state) == UPOWER_STATE_CHARGING;
}

static void
properties_changed(GDBusProxy *proxy, GVariant *changed, const char * const *invalidated, gpointer data)
{
    (void)proxy;
    (void)changed;
    (void)invalidated;

    update_battery(data);
}

static void
owner_changed(GObject *object, GParamSpec *spec, gpointer data)
{
    (void)spec;

    Battery *battery = data;
    g_autofree char *owner = g_dbus_proxy_get_name_owner(G_DBUS_PROXY(object));
    if (owner)
        update_battery(battery);
    else
        battery->info = (BatteryInfo){ 0 };
}

static void
proxy_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;

    Battery *battery = data;
    g_autoptr(GError) error = NULL;

    g_autoptr(GDBusProxy) proxy = g_dbus_proxy_new_for_bus_finish(result, &error);
    if (battery->cancel && proxy) {
        battery->proxy = g_steal_pointer(&proxy);
        g_signal_connect(battery->proxy, "g-properties-changed", G_CALLBACK(properties_changed), battery);
        g_signal_connect(battery->proxy, "notify::g-name-owner", G_CALLBACK(owner_changed), battery);
        update_battery(battery);
    } else if (battery->cancel && error) {
        g_debug("UPower unavailable: %s", error->message);
    }

    g_atomic_rc_box_release(battery);
}

Battery *
battery_new(void)
{
    Battery *battery = g_atomic_rc_box_new0(Battery);
    battery->cancel = g_cancellable_new();
    g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM,
                             G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES,
                             NULL,
                             "org.freedesktop.UPower",
                             "/org/freedesktop/UPower/devices/DisplayDevice",
                             "org.freedesktop.UPower.Device",
                             battery->cancel,
                             proxy_ready,
                             g_atomic_rc_box_acquire(battery));
    return battery;
}

BatteryInfo
battery_get_info(Battery *battery)
{
    return battery->info;
}

void
battery_free(Battery *battery)
{
    g_cancellable_cancel(battery->cancel);
    g_clear_object(&battery->cancel);
    if (battery->proxy)
        g_signal_handlers_disconnect_by_data(battery->proxy, battery);

    g_clear_object(&battery->proxy);
    g_atomic_rc_box_release(battery);
}
