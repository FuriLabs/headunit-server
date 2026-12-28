/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#include "daemon/usb.h"

#include <fcntl.h>

#define USB_CONFIG_NAME "io.FuriOS.USBConfig"
#define USB_CONFIG_PATH "/io/FuriOS/USBConfig"
#define USB_CONFIG_INTERFACE "io.FuriOS.USBConfig"
#define USB_CONFIG_TIMEOUT 10000
#define USB_ACCESSORY_DEVICE "/dev/usb_accessory"
#define USB_ACCESSORY_MODE "accessory"

struct usb_connection {
    GDBusConnection *bus;
    gchar *previous_mode;
    gboolean changed_mode;
};

static GVariant *
get_property(UsbConnection *connection, const gchar *name, GError **error)
{
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(connection->bus,
                                                            USB_CONFIG_NAME,
                                                            USB_CONFIG_PATH,
                                                            "org.freedesktop.DBus.Properties",
                                                            "Get",
                                                            g_variant_new("(ss)", USB_CONFIG_INTERFACE, name),
                                                            G_VARIANT_TYPE("(v)"),
                                                            G_DBUS_CALL_FLAGS_NONE,
                                                            USB_CONFIG_TIMEOUT,
                                                            NULL,
                                                            error);

    if (!reply)
        return NULL;

    GVariant *value = NULL;
    g_variant_get(reply, "(v)", &value);
    return value;
}

static gchar *
get_string_property(UsbConnection *connection, const gchar *name, GError **error)
{
    g_autoptr(GVariant) value = get_property(connection, name, error);

    if (!value)
        return NULL;

    if (!g_variant_is_of_type(value, G_VARIANT_TYPE_STRING)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                    "USBConfig returned an invalid %s property", name);
        return NULL;
    }

    return g_variant_dup_string(value, NULL);
}

static gboolean
set_mode(UsbConnection *connection, const gchar *mode, GError **error)
{
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(connection->bus,
                                                            USB_CONFIG_NAME,
                                                            USB_CONFIG_PATH,
                                                            USB_CONFIG_INTERFACE,
                                                            "SetUSBMode",
                                                            g_variant_new("(s)", mode),
                                                            G_VARIANT_TYPE("()"),
                                                            G_DBUS_CALL_FLAGS_NONE,
                                                            USB_CONFIG_TIMEOUT,
                                                            NULL,
                                                            error);

    return reply != NULL;
}

static gboolean
check_modes(UsbConnection *connection, GError **error)
{
    g_autoptr(GVariant) value = get_property(connection, "SupportedUSBModes", error);

    if (!value)
        return FALSE;

    if (!g_variant_is_of_type(value, G_VARIANT_TYPE_STRING_ARRAY)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "USBConfig returned invalid supported modes");
        return FALSE;
    }

    g_auto(GStrv) modes = g_variant_dup_strv(value, NULL);
    if (!g_strv_contains((const gchar * const *) modes, USB_ACCESSORY_MODE)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "USBConfig does not support accessory mode");
        return FALSE;
    }

    if (!g_strv_contains((const gchar * const *) modes, connection->previous_mode)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                    "Cannot restore USB mode '%s'", connection->previous_mode);
        return FALSE;
    }

    return TRUE;
}

static gboolean
is_retryable_error(gint error)
{
    return error == ENOENT || error == ENODEV || error == EACCES ||
           error == EBUSY || error == EINTR;
}

static gint
open_accessory(gint timeout_ms,
               GCancellable *cancellable, GError **error)
{
    gint64 deadline = g_get_monotonic_time() + (gint64) timeout_ms * 1000;
    gint saved_errno;

    for (;;) {
        if (cancellable && g_cancellable_set_error_if_cancelled(cancellable, error))
            return -1;

        gint fd = open(USB_ACCESSORY_DEVICE, O_RDWR | O_CLOEXEC);
        if (fd >= 0)
            return fd;

        saved_errno = errno;

        if (!is_retryable_error(saved_errno) || g_get_monotonic_time() >= deadline)
            break;

        g_usleep(100000);
    }

    g_set_error(error, G_IO_ERROR, g_io_error_from_errno(saved_errno),
                "Failed to open %s: %s", USB_ACCESSORY_DEVICE, g_strerror(saved_errno));
    return -1;
}

void
usb_connection_restore(UsbConnection *connection)
{
    if (!connection)
        return;

    if (connection->changed_mode) {
        g_autoptr(GError) error = NULL;
        g_autofree gchar *current = get_string_property(connection, "CurrentState", &error);

        if (!current) {
            g_warning("Failed to read USB mode during cleanup: %s", error->message);
        } else if (g_strcmp0(current, USB_ACCESSORY_MODE) == 0) {
            if (set_mode(connection, connection->previous_mode, &error))
                g_message("Restored USB mode to %s", connection->previous_mode);
            else
                g_warning("Failed to restore USB mode to %s: %s",
                          connection->previous_mode, error->message);
        } else {
            g_debug("USB mode already changed to %s; not restoring", current);
        }
    }

    g_clear_object(&connection->bus);
    g_free(connection->previous_mode);
    g_free(connection);
}

UsbConnection *
usb_connection_prepare(HeadunitContext *ctx,
                       gint timeout_ms, GCancellable *cancellable, GError **error)
{
    if (!ctx || timeout_ms < 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid USB session arguments");
        return NULL;
    }

    UsbConnection *connection = g_new0(UsbConnection, 1);
    g_autofree gchar *mounted_file = NULL;
    g_autofree gchar *current = NULL;

    connection->bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, cancellable, error);
    if (!connection->bus)
        goto fail;

    connection->previous_mode = get_string_property(connection, "CurrentState", error);
    if (!connection->previous_mode || !check_modes(connection, error))
        goto fail;

    mounted_file = get_string_property(connection, "MountedFile", error);
    if (!mounted_file)
        goto fail;

    if (*mounted_file) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_BUSY,
                            "Unmount the USB disk image before starting projection");
        goto fail;
    }

    if (cancellable && g_cancellable_set_error_if_cancelled(cancellable, error))
        goto fail;

    if (g_strcmp0(connection->previous_mode, USB_ACCESSORY_MODE) != 0) {
        g_message("Switching USB mode from %s to accessory", connection->previous_mode);
        connection->changed_mode = TRUE;

        if (!set_mode(connection, USB_ACCESSORY_MODE, error))
            goto fail;
    }

    current = get_string_property(connection, "CurrentState", error);
    if (!current)
        goto fail;

    if (g_strcmp0(current, USB_ACCESSORY_MODE) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "Expected accessory mode, got '%s'", current);
        goto fail;
    }

    gint fd = open_accessory(timeout_ms, cancellable, error);
    if (fd < 0)
        goto fail;

    if (cancellable && g_cancellable_set_error_if_cancelled(cancellable, error)) {
        close(fd);
        goto fail;
    }

    gint result = headunit_connect_fd(ctx, fd, 1);
    if (result != HEADUNIT_OK) {
        close(fd);
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "Failed to attach USB accessory to libheadunit: %d", result);
        goto fail;
    }

    g_message("USB accessory attached, waiting for Android Auto negotiation");
    return connection;

fail:
    usb_connection_restore(connection);
    return NULL;
}
