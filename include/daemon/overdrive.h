/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef OVERDRIVE_H
#define OVERDRIVE_H

#include <gio/gio.h>

/**
 * Request overdrive through the system power profiles service.
 *
 * @param cancellable Optional cancellable for connecting to the system bus
 * @return Bus connection to release with overdrive_disable(), or NULL on failure
 */
GDBusConnection *
overdrive_enable(GCancellable *cancellable);

/**
 * Disable overdrive and release the bus connection.
 *
 * @param bus Connection returned by overdrive_enable(), or NULL
 */
void
overdrive_disable(GDBusConnection *bus);

#endif
