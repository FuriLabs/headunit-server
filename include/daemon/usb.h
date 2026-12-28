/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef HEADUNIT_SERVER_USB_H
#define HEADUNIT_SERVER_USB_H

#include <gio/gio.h>
#include <headunit.h>

typedef struct usb_connection UsbConnection;

/**
 * Select accessory mode through USBConfig and attach its device to libheadunit.
 *
 * @param ctx Phone-role libheadunit context
 * @param timeout_ms Time to wait for the device node after selecting the mode
 * @param cancellable Optional cancellation for device opening
 * @param error Optional error destination
 * @return Connection to release with usb_connection_restore(), or NULL on error
 */
UsbConnection *
usb_connection_prepare(HeadunitContext *ctx,
                       gint timeout_ms, GCancellable *cancellable, GError **error);

/**
 * Restore the previous USB mode and release the connection.
 *
 * @param connection Connection returned by usb_connection_prepare(), or NULL
 */
void
usb_connection_restore(UsbConnection *connection);

#endif
