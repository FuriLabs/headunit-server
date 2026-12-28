/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Bardia Moshiri <bardia@furilabs.com>
 */

#ifndef PREVIEW_H
#define PREVIEW_H

#include <glib.h>
#include "applet/shell.h"

typedef struct preview Preview;

/**
 * Open a resizable SDL window using the Wayland video driver.
 *
 * @param width Initial window width in pixels
 * @param height Initial window height in pixels
 * @return Preview instance, or NULL on failure
 */
Preview *
preview_new(int width, int height);

/**
 * Destroy the window and SDL resources.
 *
 * @param preview Preview instance, or NULL
 */
void
preview_free(Preview *preview);

/**
 * Process local input.
 *
 * @param preview Preview instance
 * @param shell Shell receiving input events
 * @return TRUE to continue, FALSE when the window should close
 */
gboolean
preview_poll(Preview *preview, Shell *shell);

/**
 * Display the same RGB24 image surface that is sent to the encoder.
 *
 * @param preview Preview instance
 * @param surface RGB24 image surface
 * @param damage Changed pixel rectangles, or NULL for a full upload
 * @return TRUE on success, FALSE on failure
 */
gboolean
preview_draw(Preview *preview, cairo_surface_t *surface, const cairo_region_t *damage);

#endif
